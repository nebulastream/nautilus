// What the conversion does with extension operations (04-extensions.md §3.3), and type instances that this CPU does not
// have (13-nir-spec.md §8.4).
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <catch2/catch_all.hpp>
#include <cstring>

namespace nautilus::ext {
struct ExtensionRegistryTestAccess {
	static void reset();
	static void thaw();
};
} // namespace nautilus::ext

using namespace nautilus;
using namespace nautilus::ext;
using namespace nautilus::nir;

namespace {

struct Wide {
	int64_t low, high;
};
void addFallback(Wide* out, const Wide* a, const Wide* b) {
	*out = {a->low + b->low, a->high + b->high};
}
int64_t lowFallback(const Wide* a) {
	return a->low;
}
void wideFallback(Wide* out, int64_t a) {
	*out = {a, a};
}
int64_t loadFallback(const int64_t* p) {
	return *p;
}
void keepFallback(int64_t) {
}
void pokeFallback(int64_t* p) {
	++*p;
}

template <class R, class... P>
void add(const char* name, R (*fallback)(P...), TypeId result, std::vector<TypeId> operands, uint8_t traits,
         std::function<Ref(SimplifyContext&)> simplify = nullptr, EffectClass effects = EffectClass::None) {
	ExtOpInfo info;
	info.name = name;
	info.shape.a = FieldKind::Value;
	info.shape.b = operands.size() > 1 ? FieldKind::Value : FieldKind::Unused;
	info.sig.operands = static_cast<uint8_t>(operands.size());
	info.sig.operandTypes = std::move(operands);
	info.sig.result = result;
	info.traits = traits;
	info.effects = effects;
	info.simplify = std::move(simplify);
	info.nativeFallback = reinterpret_cast<void*>(fallback);
	ExtensionRegistry::instance().registerOp(std::move(info));
}

/// test.wide, and on it test.add (commutative, folds), test.low (looks through test.splat), test.splat; test.peek reads
/// memory and test.keep is not Pure.
struct Fixture {
	explicit Fixture(bool available = true, std::string cabi = "") {
		ExtensionRegistryTestAccess::reset();
		auto& registry = ExtensionRegistry::instance();
		TypeInfo type;
		type.name = "test.wide";
		type.size = type.align = 16;
		type.available = available;
		type.cabi = std::move(cabi);
		const auto wide = static_cast<TypeId>(registry.registerType(type));
		add("test.add", &addFallback, wide, {wide, wide}, TraitPure | TraitCommutative,
		    [wide](SimplifyContext& c) -> Ref {
			    const auto a = c.constantBytes(c.operands[0]), b = c.constantBytes(c.operands[1]);
			    if (a.empty() || b.empty()) {
				    return NONE;
			    }
			    Wide x, y, sum;
			    std::memcpy(&x, a.data(), sizeof(x));
			    std::memcpy(&y, b.data(), sizeof(y));
			    addFallback(&sum, &x, &y);
			    return c.makeConstant(wide, std::as_bytes(std::span(&sum, 1)));
		    });
		const auto splat = add_splat(wide);
		add("test.low", &lowFallback, TypeId::I64, {wide}, TraitPure, [splat](SimplifyContext& c) -> Ref {
			if (const auto bytes = c.constantBytes(c.operands[0]); !bytes.empty()) {
				int64_t low;
				std::memcpy(&low, bytes.data(), sizeof(low));
				return c.makeConstant(TypeId::I64, static_cast<uint64_t>(low));
			}
			const auto* definition = c.definition(c.operands[0]);
			return definition != nullptr && definition->op == splat ? c.extensionOperands(c.operands[0])[0] : NONE;
		});
		add("test.peek", &loadFallback, TypeId::I64, {TypeId::Ptr}, TraitPure, nullptr, EffectClass::Read);
		add("test.keep", &keepFallback, TypeId::Void, {TypeId::I64}, 0);
	}

private:
	static uint16_t add_splat(TypeId wide) {
		add("test.splat", &wideFallback, wide, {TypeId::I64}, TraitPure);
		return *ExtensionRegistry::instance().findOp("test.splat");
	}
};

std::string converted(const std::string& body, bool traits = true) {
	auto parsed = parse("nir 1.0\nmodule \"m\"\n" + body);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.ok());
	conversion::ConversionOptions options;
	options.useExtensionTraits = traits;
	const auto ssa = conversion::convert(*parsed.module, options);
	std::string problems;
	for (const auto& diagnostic : verify(ssa)) {
		problems += diagnostic.str() + "\n";
	}
	CHECK(problems == "");
	return print(ssa);
}

size_t count(const std::string& text, const std::string& what) {
	size_t n = 0;
	for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
		++n;
	}
	return n;
}

} // namespace

TEST_CASE("the conversion merges equal pure operations and drops the dead ones", "[conversion][extension]") {
	Fixture fixture;
	const std::string body = "func export pressa @f : (i64, i64) -> i64 {\n"
	                         "^b0(%0: i64, %1: i64):\n"
	                         "  %2 = test.splat %0 : !test.wide\n"
	                         "  %3 = test.splat %1 : !test.wide\n"
	                         "  %4 = test.add %2, %3 : !test.wide\n"
	                         "  %5 = test.add %3, %2 : !test.wide\n" // commutative
	                         "  %6 = test.low %4 : i64\n"
	                         "  %7 = test.low %5 : i64\n"
	                         "  %8 = test.add %4, %4 : !test.wide\n" // dead
	                         "  [9] test.keep %0\n"
	                         "  [10] test.keep %0\n" // not Pure: neither merged nor dropped
	                         "  %11 = add %6, %7\n"
	                         "  [12] ret %11\n"
	                         "}\n";
	const auto text = converted(body);
	INFO(text);
	CHECK(count(text, "= test.add") == 1);
	CHECK(count(text, "= test.low") == 1);
	CHECK(count(text, "= test.splat") == 2);
	CHECK(count(text, "test.keep %") == 2);
	// with the traits ignored everything is where it was recorded
	const auto kept = converted(body, false);
	INFO(kept);
	CHECK(count(kept, "= test.add") == 3);
	CHECK(count(kept, "= test.low") == 2);
	CHECK(count(kept, "test.keep %") == 2);
}

TEST_CASE("the conversion folds with the hook of an operation", "[conversion][extension]") {
	Fixture fixture;
	const std::string one = "x\"01000000000000000200000000000000\":!test.wide";
	const auto folded = converted("func export pressa @f : (i64) -> i64 {\n"
	                              "^b0(%0: i64):\n"
	                              "  %1 = test.add " +
	                              one + ", " + one +
	                              " : !test.wide\n"
	                              "  %2 = test.low %1 : i64\n"
	                              "  [3] ret %2\n"
	                              "}\n");
	INFO(folded);
	CHECK(count(folded, "test.add") == 0);
	CHECK(count(folded, "test.low") == 0);
	CHECK(count(folded, "ret 2:i64") == 1);
	// the hook sees what defines an operand, also through a variable that has one value
	const auto through = converted("func export pressa @f : (i64) -> i64 {\n"
	                               "^b0(%0: i64):\n"
	                               "  %1 = test.splat %0 : !test.wide\n"
	                               "  %2 = test.low %1 : i64\n"
	                               "  [3] ret %2\n"
	                               "}\n");
	INFO(through);
	CHECK(count(through, "test.") == 0);
	CHECK(count(through, "ret %0") == 1);
}

TEST_CASE("the hook folds again once the variable of a loop turns out to have one value", "[conversion][extension]") {
	Fixture fixture;
	// %2 is assigned what it holds, so that only the end of the loop shows that it is the splat of %0
	const auto text = converted("func export pressa @f : (i64) -> i64 {\n"
	                            "^b0(%0: i64):\n"
	                            "  %1 = test.splat %0 : !test.wide\n"
	                            "  %2 = var %1\n"
	                            "  %3 = var 0:i64\n"
	                            "  %4 = var 0:i64\n"
	                            "  [5] br ^b1\n"
	                            "^b1:\n"
	                            "  %6 = cmp.lt.s %3, %0\n"
	                            "  [7] condbr %6, ^b2, ^b3\n"
	                            "^b2:\n"
	                            "  %8 = test.low %2 : i64\n"
	                            "  %9 = add %4, %8\n"
	                            "  [10] assign %4, %9\n"
	                            "  %11 = var %2\n"
	                            "  [12] assign %2, %11\n"
	                            "  %13 = add %3, 1:i64\n"
	                            "  [14] assign %3, %13\n"
	                            "  [15] br ^b1\n"
	                            "^b3:\n"
	                            "  [16] ret %4\n"
	                            "}\n");
	INFO(text);
	CHECK(count(text, "test.") == 0);
}

TEST_CASE("what a plugin does not call portable keeps a module out of an image for others", "[artifact][extension]") {
	const auto reason = [](bool typeIsPortable, bool opIsPortable, const std::string& body) {
		ExtensionRegistryTestAccess::reset();
		auto& registry = ExtensionRegistry::instance();
		TypeInfo type;
		type.name = "test.wide";
		type.size = type.align = 16;
		type.portable = typeIsPortable;
		registry.registerType(type);
		ExtOpInfo op;
		op.name = "test.op";
		op.portable = opIsPortable;
		op.shape.a = FieldKind::Value;
		op.sig.operands = 1;
		op.sig.result = TypeId::I64;
		op.expand = [](ExpandContext&) {
		};
		registry.registerOp(op);
		auto parsed = parse("nir 1.0\nfunc export @f : (i64) -> i64 {\n^b0(%0: i64):\n" + body + "}\n");
		INFO((parsed.error ? parsed.error->str() : std::string()));
		REQUIRE(parsed.ok());
		// a process asks once whether anything registered is not portable, and keeps the answer from the freeze on
		ExtensionRegistryTestAccess::thaw();
		return scanEligibility(*parsed.module).reason();
	};
	const std::string constant = "  %1 = test.op x\"01000000000000000200000000000000\":!test.wide : i64\n  ret %1\n";
	const std::string operation = "  %1 = test.op %0 : i64\n  ret %1\n";
	const std::string plain = "  ret %0\n";
	CHECK(reason(true, true, constant).empty());
	CHECK(reason(false, true, constant) == "extension.nonPortable");
	CHECK(reason(true, false, operation) == "extension.nonPortable");
	// what is registered but not used does not matter
	CHECK(reason(false, false, plain).empty());
	CHECK(reason(false, true, operation).empty());
}

TEST_CASE("a pure operation that reads memory is not merged across a store", "[conversion][extension]") {
	Fixture fixture;
	const auto text = converted("func export pressa @f : (ptr) -> i64 {\n"
	                            "^b0(%0: ptr):\n"
	                            "  %1 = test.peek %0 : i64\n"
	                            "  %2 = test.peek %0 : i64\n"
	                            "  %3 = add %1, %2\n"
	                            "  [4] store %0, %3\n"
	                            "  %5 = test.peek %0 : i64\n"
	                            "  %6 = add %3, %5\n"
	                            "  [7] ret %6\n"
	                            "}\n");
	INFO(text);
	CHECK(count(text, "= test.peek") == 2);
}

TEST_CASE("pure operations are merged into dominated blocks, reads only if no operation between writes",
          "[conversion][extension]") {
	Fixture fixture;
	add("test.poke", &pokeFallback, TypeId::Void, {TypeId::Ptr}, 0, nullptr, EffectClass::Write);
	// the header is entered from the latch too, so what the body writes reaches the reads in it
	auto loop = [](const std::string& body) {
		return converted("func export pressa @f : (ptr, i64) -> i64 {\n"
		                 "^b0(%0: ptr, %1: i64):\n"
		                 "  %2 = var 0:i64\n"
		                 "  %3 = test.peek %0 : i64\n"
		                 "  %4 = load %0 : i64\n"
		                 "  [5] br ^b1\n"
		                 "^b1:\n"
		                 "  %6 = test.peek %0 : i64\n"
		                 "  %7 = load %0 : i64\n"
		                 "  %8 = add %6, %7\n"
		                 "  %9 = cmp.lt.s %2, %8\n"
		                 "  [10] condbr %9, ^b2, ^b3\n"
		                 "^b2:\n"
		                 "  [11] " +
		                 body +
		                 "\n"
		                 "  [12] assign %2, %1\n"
		                 "  [13] br ^b1\n"
		                 "^b3:\n"
		                 "  %14 = add %3, %4\n"
		                 "  [15] ret %14\n"
		                 "}\n");
	};
	const auto writes = loop("test.poke %0");
	INFO(writes);
	CHECK(count(writes, "= test.peek") == 2);
	CHECK(count(writes, "= load") == 2);
	const auto keeps = loop("test.keep %1");
	INFO(keeps);
	CHECK(count(keeps, "= test.peek") == 1);
	CHECK(count(keeps, "= load") == 1);
}

TEST_CASE("NIR-V071 the types of the operands", "[verifier][extension]") {
	Fixture fixture;
	auto parsed = parse("nir 1.0\nmodule \"m\"\n"
	                    "func export @f : (i64) -> i64 {\n"
	                    "^b0(%0: i64):\n"
	                    "  %1 = test.low %0 : i64\n"
	                    "  ret %1\n"
	                    "}\n");
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.module);
	const auto& diagnostics = parsed.verifierDiagnostics;
	REQUIRE(diagnostics.size() == 1);
	CHECK(diagnostics[0].code == DiagCode::V071);
	CHECK(diagnostics[0].message.find("operand 0") != std::string::npos);
}

TEST_CASE("an image with an unavailable type in an exported signature is rejected", "[image][extension]") {
	const auto program = [](const char* visibility) {
		return std::string("nir 1.0\nmodule \"m\"\nfunc ") + visibility +
		       "@f : (!test.wide) -> !test.wide {\n"
		       "^b0(%0: !test.wide):\n"
		       "  %1 = test.add %0, %0 : !test.wide\n"
		       "  ret %1\n"
		       "}\n"
		       "func export @g : (i64) -> i64 {\n"
		       "^b0(%0: i64):\n"
		       "  %1 = test.splat %0 : !test.wide\n"
		       "  %2 = test.low %1 : i64\n"
		       "  ret %2\n"
		       "}\n";
	};
	const auto imageOf = [](const std::string& text) {
		auto parsed = parse(text);
		INFO((parsed.error ? parsed.error->str() : std::string()));
		REQUIRE(parsed.ok());
		CHECK(verify(*parsed.module).empty());
		return writeImage(*parsed.module);
	};
	LoadOptions options;
	options.ignoreProcessToken = true;
	std::vector<uint8_t> exported, internal;
	{
		// where it is written, the CPU has the registers of the type
		Fixture host(true, "__m512");
		exported = imageOf(program("export "));
		internal = imageOf(program(""));
		CHECK(loadImage(exported, options).ok());
	}
	// the instance is registered on every CPU, but not available on this one
	Fixture host(false, "__m512");
	const auto rejected = loadImage(exported, options);
	REQUIRE_FALSE(rejected.ok());
	CHECK(rejected.error->code == DiagCode::L017);
	INFO(rejected.error->message);
	CHECK(rejected.error->message.find("NIR-V035") != std::string::npos);
	// inside a module the type and its operations are usable through the fallbacks
	const auto accepted = loadImage(internal, options);
	INFO((accepted.error ? accepted.error->message : std::string()));
	CHECK(accepted.ok());
}
