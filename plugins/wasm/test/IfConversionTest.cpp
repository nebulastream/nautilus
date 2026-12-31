// The step before the lowering that replaces small `if`s. What the result computes is tested by the .nir programs,
// ifconversion.nir above all; here is which branches it replaces, and that the result is valid.
#include "IfConversion.hpp"
#include "NirPrograms.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace nautilus;
using nautilus::wasm::test::nirPrograms;
using wasm::detail::convertIfs;
using wasm::detail::SpareMemory;

namespace {

uint64_t scratch = 0;
const SpareMemory ALL {.readableNull = true, .scratch = &scratch};

nir::Module parse(const std::string& text) {
	auto parsed = nir::parse(text);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.ok());
	return std::move(*parsed.module);
}

void requireValid(const nir::Module& module) {
	std::string problems;
	for (const auto& diagnostic : nir::verify(module)) {
		problems += diagnostic.str() + "\n";
	}
	INFO(problems + nir::print(module));
	REQUIRE(problems.empty());
}

size_t count(const nir::Module& module, nir::Op op) {
	size_t result = 0;
	for (uint32_t f = 0; f < module.functions.size(); ++f) {
		const auto insts = module.functionInsts(f);
		result += std::count_if(insts.begin(), insts.end(),
		                        [&](const auto& inst) { return inst.op == static_cast<uint16_t>(op); });
	}
	return result;
}

/// `if (condition) %0 = <side>;`, where the side has the operands %0 (of `type`), %1 (a pointer) and %2 (the
/// condition).
std::string ifOf(const std::string& type, const std::string& side, const std::string& weight = "") {
	return "nir 1.0\npointer #p0 = callee symbol \"callee\"\ncallee #c0 = external #p0 : (i64) -> i64\n"
	       "func export @f : (" +
	       type + ", ptr, bool zext) -> " + type + " {\n^b0(%0: " + type +
	       ", %1: ptr, %2: bool):\n  condbr %2, ^b1, ^b2(%0)" + weight + "\n^b1:\n" + side + "^b2(%9: " + type +
	       "):\n  ret %9\n}\n";
}

} // namespace

TEST_CASE("Wasm: a small if becomes a select", "[wasm]") {
	SECTION("an update chooses the operand") {
		const auto module = convertIfs(parse(ifOf("i64", R"(  %4 = load %1 : i64
  %5 = mul %4, 3:i64
  %6 = bxor %5, 5:i64
  %7 = add %0, %6
  br ^b2(%7)
)")),
		                               ALL);
		REQUIRE(module);
		requireValid(*module);
		REQUIRE(count(*module, nir::Op::CondBr) == 0);
		REQUIRE(module->functionBlocks(0).size() == 1);
		REQUIRE(count(*module, nir::Op::Select) == 2); // the address and the operand
		// the sum is the last operation, not a choice
		const auto insts = module->functionInsts(0);
		REQUIRE(static_cast<nir::Op>(insts[insts.size() - 2].op) == nir::Op::Add);
	}
	SECTION("another value is chosen itself") {
		const auto module = convertIfs(parse(ifOf("i64", R"(  %4 = bnot %0
  %5 = bnot %4
  %6 = bnot %5
  %7 = mul %0, 3:i64
  br ^b2(%7)
)")),
		                               {});
		REQUIRE(module);
		requireValid(*module);
		REQUIRE(count(*module, nir::Op::Select) == 1);
	}
}

TEST_CASE("Wasm: an if that has to stay a branch", "[wasm]") {
	const std::string add = "  %4 = add %0, 1:i64\n  %5 = add %4, 1:i64\n  %6 = add %5, 1:i64\n  %7 = add %6, 1:i64\n";
	const std::string end = "  br ^b2(%7)\n";
	REQUIRE(convertIfs(parse(ifOf("i64", add + end)), ALL));

	SECTION("a call") {
		const auto text = ifOf("i64", "  %4 = call #c0(%0)\n  %5 = add %4, 1:i64\n  %6 = add %5, 1:i64\n"
		                              "  %7 = add %6, 1:i64\n" +
		                                  end);
		REQUIRE_FALSE(convertIfs(parse(text), ALL));
	}
	SECTION("a division") {
		const auto text = ifOf("i64", "  %4 = div.s %0, 3:i64\n  %5 = add %4, 1:i64\n  %6 = add %5, 1:i64\n"
		                              "  %7 = add %6, 1:i64\n" +
		                                  end);
		REQUIRE_FALSE(convertIfs(parse(text), ALL));
	}
	SECTION("a load, where nothing can be read instead, and a store") {
		const auto load = parse(ifOf("i64", "  %4 = load %1 : i64\n  %5 = add %4, 1:i64\n  %6 = add %5, 1:i64\n"
		                                    "  %7 = add %6, 1:i64\n" +
		                                        end));
		REQUIRE(convertIfs(load, ALL));
		REQUIRE_FALSE(convertIfs(load, {}));
		const auto store = parse(ifOf("i64", "  store %1, %0\n  %5 = add %0, 1:i64\n  %6 = add %5, 1:i64\n"
		                                     "  %7 = add %6, 1:i64\n" +
		                                         end));
		REQUIRE(convertIfs(store, ALL));
		REQUIRE_FALSE(convertIfs(store, {.readableNull = true}));
	}
	SECTION("a float that is no update") {
		const auto text = ifOf("f64", "  %4 = add %0, 1:f64\n  %5 = add %4, 1:f64\n  %6 = add %5, 1:f64\n"
		                              "  %7 = mul %6, 2:f64\n" +
		                                  end);
		REQUIRE_FALSE(convertIfs(parse(text), ALL));
	}
}

TEST_CASE("Wasm: the ifs of the .nir programs", "[wasm]") {
	size_t converted = 0;
	for (const auto& path : nirPrograms()) {
		std::ifstream in(path);
		std::stringstream text;
		text << in.rdbuf();
		INFO(path);
		if (const auto module = convertIfs(parse(text.str()), ALL)) {
			++converted;
			requireValid(*module);
		}
	}
	REQUIRE(converted > 5);
}

TEST_CASE("Wasm: ten thousand ifs in a row", "[wasm]") {
	std::stringstream text;
	constexpr uint32_t COUNT = 10000;
	text << "nir 1.0\nfunc export @f : (i64) -> i64 {\n^b0(%0: i64):\n";
	uint32_t value = 0, next = 1;
	for (uint32_t i = 0; i < COUNT; ++i) {
		text << "  %" << next << " = cmp.gt.s %" << value << ", " << i << ":i64\n  condbr %" << next << ", ^b"
		     << 2 * i + 1 << ", ^b" << 2 * i + 2 << "(%" << value << ")\n^b" << 2 * i + 1 << ":\n  %" << next + 2
		     << " = add %" << value << ", 3:i64\n  br ^b" << 2 * i + 2 << "(%" << next + 2 << ")\n^b" << 2 * i + 2
		     << "(%" << next + 4 << ": i64):\n";
		value = next + 4;
		next += 5;
	}
	text << "  ret %" << value << "\n}\n";
	const auto module = convertIfs(parse(text.str()), {});
	REQUIRE(module);
	requireValid(*module);
	REQUIRE(module->functionBlocks(0).size() == 1);
}
