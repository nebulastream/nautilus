// Runtime bindings as a parameter (docs/plans/nautilus-0.4/21-aot.md §4.4).
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/BindingContext.hpp"
#include <catch2/catch_all.hpp>

using namespace nautilus;

namespace {

nir::Module parseOk(const std::string& text) {
	auto r = nir::parse(text);
	std::string all = r.error ? r.error->str() : "";
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

passes::BindingContext rewritten(const std::string& text) {
	auto result = passes::bindingsToContext(parseOk(text));
	std::string all;
	for (auto& d : nir::verify(result.module)) {
		all += d.str() + "\n";
	}
	INFO(all + nir::print(result.module));
	REQUIRE(all.empty());
	REQUIRE(nir::print(result.module).find("bind.addr") == std::string::npos);
	return result;
}

/// The text of function `name`, from its header to the closing brace.
std::string function(const nir::Module& m, const std::string& name) {
	const auto text = nir::print(m);
	const auto at = text.find("@" + name + " : (", text.find("func"));
	INFO(text);
	REQUIRE(at != std::string::npos);
	return text.substr(at, text.find("\n}", at) - at);
}

const std::string HEADER = R"(nir 1.0
binding #b0 = "z/total" : i64 size 8 align 8
binding #b1 = "a/count" : i64 size 8 align 8
)";

} // namespace

TEST_CASE("Binding context: a function loads the addresses once, at its entry", "[nir][passes][bindings]") {
	const auto r = rewritten(HEADER + R"(
func export @f : (i64) -> i64 {
^b0(%0: i64):
  br ^b1(0:i64)
^b1(%2: i64):
  %3 = bind.addr #b0
  %4 = load %3 : i64
  %5 = bind.addr #b0
  store %5, %4
  %7 = bind.addr #b1
  store %7, %2
  %9 = add %2, 1:i64
  %10 = cmp.lt.s %9, %0
  condbr %10, ^b1(%9), ^b2
^b2:
  ret %2
}
)");
	CHECK(r.fields == std::vector<uint32_t> {1, 0}); // by identity
	const auto text = function(r.module, "f");
	CHECK(text.find("(ptr, i64) -> i64") != std::string::npos);
	const auto entry = text.substr(0, text.find("^b1("));
	const auto loop = text.substr(entry.size());
	CHECK(entry.find("load") != std::string::npos);
	CHECK(entry.find("add %0, 8:i64") != std::string::npos);
	CHECK(std::count(loop.begin(), loop.end(), '\n') > 0);
	CHECK(loop.find(": ptr") == std::string::npos);
}

TEST_CASE("Binding context: calls pass it on where it is needed", "[nir][passes][bindings]") {
	const auto r = rewritten(HEADER + R"(
callee #c0 = internal @uses : (i64) -> i64
callee #c1 = internal @plain : (i64) -> i64
callee #c2 = internal @between : (i64) -> i64

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c2(%0)
  %2 = call #c1(%1)
  ret %2
}

func @between : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  ret %1
}

func @uses : (i64) -> i64 {
^b0(%0: i64):
  %1 = bind.addr #b0
  %2 = load %1 : i64
  ret %2
}

func @plain : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}

func export @other : () -> i64 {
^b0:
  ret 1:i64
}
)");
	CHECK(function(r.module, "between").find("(ptr, i64) -> i64") != std::string::npos);
	CHECK(function(r.module, "uses").find("(ptr, i64) -> i64") != std::string::npos);
	CHECK(function(r.module, "plain").find("(i64) -> i64") != std::string::npos);
	// every exported function has it, so that a change of the code does not change the signature
	CHECK(function(r.module, "other").find("(ptr) -> i64") != std::string::npos);
}

TEST_CASE("Binding context: an entry block that is a loop header", "[nir][passes][bindings]") {
	const auto r = rewritten(HEADER + R"(
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = bind.addr #b0
  store %1, %0
  %3 = sub %0, 1:i64
  %4 = cmp.gt.s %3, 0:i64
  condbr %4, ^b0(%3), ^b1
^b1:
  ret %3
}
)");
	const auto text = function(r.module, "f");
	CHECK(text.find("load") < text.find("^b1("));
	CHECK(r.module.functions[0].blockCount == 3);
}

TEST_CASE("Binding context: a function whose address is taken", "[nir][passes][bindings]") {
	SECTION("keeps its type if it uses no binding") {
		const auto r = rewritten(HEADER + R"(
callee #c0 = internal @plain : (i64) -> i64

func export @plain : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = funcaddr #c0
  %2 = call.indirect %1(%0) : (i64) -> i64
  ret %2
}
)");
		CHECK(function(r.module, "plain").find("(ptr, i64) -> i64") != std::string::npos);
		CHECK(function(r.module, "plain_by_address").find("(i64) -> i64") != std::string::npos);
	}
	SECTION("cannot use one") {
		const auto r = passes::bindingsToContext(parseOk(HEADER + R"(
callee #c0 = internal @uses : () -> i64

func @uses : () -> i64 {
^b0:
  %0 = bind.addr #b0
  %1 = load %0 : i64
  ret %1
}

func export @f : () -> ptr {
^b0:
  %0 = funcaddr #c0
  ret %0
}
)"));
		CHECK(r.refused == std::vector<uint32_t> {0});
	}
}
