// The reference evaluator of the tests (../common/NirEval.hpp) is the oracle for every pass and backend: what it gets
// wrong, they are compared against.
#include "../common/NirEval.hpp"
#include "nautilus/nir/Parser.hpp"
#include <array>
#include <catch2/catch_all.hpp>

using namespace nautilus::nir;

namespace {

Module parseOk(const std::string& text) {
	auto r = parse(text);
	std::string all = r.error ? r.error->str() + "\n" : "";
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

} // namespace

TEST_CASE("the evaluator compares a narrow block argument with its sign", "[nir][eval]") {
	// the counter is an argument of the loop header: a compare that does not know its type reads -3 as 4294967293
	auto m = parseOk(R"(nir 1.0

func export @rows : (i32) -> i64 {
^b0(%0: i32):
  br ^b1(0:i32, 0:i64)
^b1(%2: i32, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3
^b2:
  %6 = add %2, 1:i32
  %7 = add %3, 1:i64
  br ^b1(%6, %7)
^b3:
  ret %3
}
)");
	test::Evaluator eval(m);
	const auto rows = [&](int32_t n) {
		std::array<uint64_t, 1> args {static_cast<uint32_t>(n)};
		return eval.call("rows", args);
	};
	CHECK(rows(5) == 5);
	CHECK(rows(0) == 0);
	CHECK(rows(-3) == 0);
}
