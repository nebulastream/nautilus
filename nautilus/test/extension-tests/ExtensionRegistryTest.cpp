#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include <atomic>
#include <catch2/catch_all.hpp>
#include <thread>

namespace nautilus::ext {

/// The test-only reset (04 §3.7): it exists only in this binary.
struct ExtensionRegistryTestAccess {
	static void reset();
	static void resetWithCore();
	static void thaw();
};

void ExtensionRegistryTestAccess::reset() {
	auto& r = ExtensionRegistry::instance();
	std::lock_guard<std::mutex> lock(r.mutex_);
	r.frozen_.store(false);
	r.types_.clear();
	r.ops_.clear();
	r.intrinsics_.clear();
	r.passes_.clear();
	r.composedOps_.clear();
	r.byName_.clear();
	r.byFallback_.clear();
	r.locks_.store(0);
}

void ExtensionRegistryTestAccess::thaw() {
	ExtensionRegistry::instance().frozen_.store(false);
}

void ExtensionRegistryTestAccess::resetWithCore() {
	reset();
	auto& r = ExtensionRegistry::instance();
	ExtensionRegistry fresh; // registers the core intrinsics into itself
	std::lock_guard<std::mutex> lock(r.mutex_);
	r.intrinsics_ = fresh.intrinsics_;
	r.byName_ = fresh.byName_;
	r.byFallback_ = fresh.byFallback_;
}

} // namespace nautilus::ext

using namespace nautilus::ext;
using nautilus::nir::TypeId;

namespace {

ExtensionRegistry& fresh() {
	ExtensionRegistryTestAccess::reset();
	return ExtensionRegistry::instance();
}

TypeInfo typeNamed(std::string name) {
	TypeInfo t;
	t.name = std::move(name);
	t.size = 16;
	t.align = 16;
	t.regClass = RegClass::Vector;
	return t;
}

ExtOpInfo opNamed(std::string name) {
	ExtOpInfo o;
	o.name = std::move(name);
	o.expand = [](ExpandContext&) {
	};
	return o;
}

void nativeFallback() {
}
void otherFallback() {
}
void thunk() {
}

IntrinsicInfo intrinsicNamed(std::string name, void (*fallback)() = nativeFallback) {
	IntrinsicInfo i;
	i.name = std::move(name);
	i.signature = {0}; // void()
	i.attrs = 1u << 4; // noUnwind
	i.fallback = reinterpret_cast<void*>(fallback);
	return i;
}

} // namespace

TEST_CASE("types and operations get dense ids", "[registry]") {
	auto& r = fresh();
	REQUIRE(r.registerType(typeNamed("simd.vec<f32,8>")) == 16);
	REQUIRE(r.registerType(typeNamed("builtin.i128")) == 17);
	REQUIRE(r.registerOp(opNamed("simd.add")) == 256);
	REQUIRE(r.registerOp(opNamed("simd.sub")) == 257);
	REQUIRE(r.registerIntrinsic(intrinsicNamed("builtin.prefetch")) == 0);
	REQUIRE(r.registerPass("simd.legalize") == 0);
	r.freeze();
	REQUIRE(*r.findType("builtin.i128") == 17);
	REQUIRE(r.type(16)->name == "simd.vec<f32,8>");
	REQUIRE(r.type(15) == nullptr);
	REQUIRE(r.type(18) == nullptr);
	REQUIRE(*r.findOp("simd.sub") == 257);
	REQUIRE(r.op(256)->name == "simd.add");
	REQUIRE(r.op(255) == nullptr);
	REQUIRE(r.op(258) == nullptr);
	REQUIRE(*r.findIntrinsic("builtin.prefetch") == 0);
	REQUIRE_FALSE(r.findType("nope.type"));
	REQUIRE_FALSE(r.findOp("simd.vec<f32,8>")); // a type is not an op
	REQUIRE(r.typeCount() == 2);
	REQUIRE(r.opCount() == 2);
	REQUIRE(r.intrinsicCount() == 1);
}

TEST_CASE("at most 240 extension types", "[registry]") {
	auto& r = fresh();
	for (int i = 0; i < 240; ++i) {
		REQUIRE(r.registerType(typeNamed("test.t" + std::to_string(i))) == 16 + i);
	}
	REQUIRE_THROWS_AS(r.registerType(typeNamed("test.one_more")), RegistrationError);
}

TEST_CASE("duplicates are rejected", "[registry]") {
	auto& r = fresh();
	r.registerType(typeNamed("test.t"));
	r.registerOp(opNamed("test.op"));
	r.registerIntrinsic(intrinsicNamed("test.fn"));
	r.registerPass("test.pass");
	REQUIRE_THROWS_AS(r.registerType(typeNamed("test.t")), RegistrationError);
	REQUIRE_THROWS_AS(r.registerOp(opNamed("test.op")), RegistrationError);
	REQUIRE_THROWS_AS(r.registerIntrinsic(intrinsicNamed("test.fn", otherFallback)), RegistrationError);
	REQUIRE_THROWS_AS(r.registerPass("test.pass"), RegistrationError);
	// the same name in another namespace of the registry is fine
	REQUIRE_NOTHROW(r.registerOp(opNamed("test.t")));
}

TEST_CASE("an invalid registration is rejected", "[registry]") {
	auto& r = fresh();
	auto badAlign = typeNamed("test.align");
	badAlign.align = 3;
	REQUIRE_THROWS_AS(r.registerType(badAlign), RegistrationError);
	auto noParts = typeNamed("test.parts");
	noParts.parts = 0;
	REQUIRE_THROWS_AS(r.registerType(noParts), RegistrationError);
	ExtOpInfo noFallback;
	noFallback.name = "test.nofallback";
	REQUIRE_THROWS_AS(r.registerOp(noFallback), RegistrationError);
	noFallback.targets = 1; // target-restricted operations may omit the fallback
	REQUIRE_NOTHROW(r.registerOp(noFallback));
	auto untyped = opNamed("test.untyped");
	untyped.nativeFallback = reinterpret_cast<void*>(&nativeFallback);
	untyped.sig.operands = 1;
	REQUIRE_THROWS_WITH(r.registerOp(untyped),
	                    Catch::Matchers::ContainsSubstring("'test.untyped' has to state the type of every operand"));
	auto noFn = intrinsicNamed("test.nofn");
	noFn.fallback = nullptr;
	REQUIRE_THROWS_AS(r.registerIntrinsic(noFn), RegistrationError);
	auto noSig = intrinsicNamed("test.nosig");
	noSig.signature.clear();
	REQUIRE_THROWS_AS(r.registerIntrinsic(noSig), RegistrationError);
}

TEST_CASE("a composed operation has a name of its own", "[registry]") {
	auto& r = fresh();
	const auto composed = [](std::string name) {
		ComposedOpInfo info;
		info.name = std::move(name);
		info.result = TypeId::I64;
		info.operandTypes = {TypeId::I64};
		info.record = [](nautilus::tracing::TracingInterface&, std::span<const nautilus::tracing::TypedValueRef> in) {
			return in[0];
		};
		return info;
	};
	const auto id = r.registerComposedOp(composed("vec.twice"));
	CHECK(r.findComposedOp("vec.twice") == id);
	CHECK(r.composedOp(id)->operandTypes.size() == 1);
	CHECK_FALSE(r.findOp("vec.twice").has_value());
	CHECK_FALSE(r.findComposedOp("vec.thrice").has_value());
	CHECK(r.composedOp(id + 1) == nullptr);

	CHECK_THROWS_AS(r.registerComposedOp(composed("vec.twice")), RegistrationError);
	CHECK_THROWS_AS(r.registerOp(opNamed("vec.twice")), RegistrationError);
	CHECK_THROWS_AS(r.registerIntrinsic(intrinsicNamed("vec.twice")), RegistrationError);
	r.registerOp(opNamed("vec.add"));
	CHECK_THROWS_AS(r.registerComposedOp(composed("vec.add")), RegistrationError);
	CHECK_THROWS_AS(r.registerComposedOp(composed("core.twice")), RegistrationError);
	auto nothing = composed("vec.nothing");
	nothing.record = nullptr;
	CHECK_THROWS_AS(r.registerComposedOp(std::move(nothing)), RegistrationError);
	r.freeze();
	CHECK_THROWS_AS(r.registerComposedOp(composed("vec.late")), RegistrationError);
	CHECK(r.findComposedOp("vec.twice") == id);
}

TEST_CASE("a may-throw intrinsic needs a capture thunk", "[registry]") {
	auto& r = fresh();
	auto i = intrinsicNamed("test.mayThrow");
	i.attrs = 0;
	REQUIRE_THROWS_AS(r.registerIntrinsic(i), RegistrationError);
	i.captureThunk = reinterpret_cast<void*>(thunk);
	REQUIRE_NOTHROW(r.registerIntrinsic(i));
	r.freeze();
	REQUIRE(r.intrinsic(*r.findIntrinsic("test.mayThrow"))->captureThunk == reinterpret_cast<void*>(thunk));
}

TEST_CASE("a traced fallback address finds its intrinsic", "[registry]") {
	auto& r = fresh();
	r.registerIntrinsic(intrinsicNamed("test.a", nativeFallback));
	r.registerIntrinsic(intrinsicNamed("test.b", otherFallback));
	r.freeze();
	REQUIRE(*r.findIntrinsicByFallback(reinterpret_cast<void*>(otherFallback)) == 1);
	REQUIRE_FALSE(r.findIntrinsicByFallback(reinterpret_cast<void*>(thunk)));
}

TEST_CASE("registration after the freeze throws and names the freeze point", "[registry]") {
	auto& r = fresh();
	r.registerType(typeNamed("test.early"));
	REQUIRE_FALSE(r.frozen());
	r.freeze();
	REQUIRE(r.frozen());
	r.freeze(); // idempotent
	for (auto&& attempt : std::vector<std::function<void()>> {
	         [&] { r.registerType(typeNamed("test.late")); }, [&] { r.registerOp(opNamed("test.late")); },
	         [&] { r.registerIntrinsic(intrinsicNamed("test.late")); }, [&] { r.registerPass("test.late"); }}) {
		try {
			attempt();
			FAIL("late registration did not throw");
		} catch (RegistrationError& e) {
			std::string m = e.what();
			REQUIRE(m.find("test.late") != std::string::npos);
			REQUIRE(m.find("before the first NautilusEngine") != std::string::npos);
		}
	}
	REQUIRE(r.typeCount() == 1);
}

TEST_CASE("reserved plugin names are rejected", "[registry]") {
	auto& r = fresh();
	// core mnemonics of 13 §5 and the first component of one
	for (auto* name : {"div.x", "rem.x", "cmp.x", "cast.x", "call.x", "ptr.x", "bind.x", "data.x", "shr.x", "add.x",
	                   "load.x", "select.x", "funcaddr.x"}) {
		INFO(name);
		REQUIRE_THROWS_AS(r.registerOp(opNamed(name)), RegistrationError);
	}
	// type names of §2
	for (auto* name : {"i64.x", "f32.x", "bool.x", "void.x", "i8.x"}) {
		INFO(name);
		REQUIRE_THROWS_AS(r.registerType(typeNamed(name)), RegistrationError);
	}
	// keywords of the text form and `nir`
	for (auto* name : {"nir.x", "func.x", "module.x", "extension.x", "unwind.x", "thunk.x", "pad.x", "attrs.x"}) {
		INFO(name);
		REQUIRE_THROWS_AS(r.registerIntrinsic(intrinsicNamed(name)), RegistrationError);
	}
	// the name must be <plugin>.<name> with a plugin of lowercase letters, digits and '_'
	for (auto* name : {"nodot", "trailing.", ".leading", "Upper.x", "9digit.x", "a-b.x"}) {
		INFO(name);
		REQUIRE_THROWS_AS(r.registerOp(opNamed(name)), RegistrationError);
	}
	REQUIRE_NOTHROW(r.registerOp(opNamed("simd.add")));
	REQUIRE_NOTHROW(r.registerOp(opNamed("my_plugin2.op")));
	REQUIRE_NOTHROW(r.registerType(typeNamed("builtin.i128")));
}

TEST_CASE("the core prefix is reserved for the core", "[registry]") {
	auto& r = fresh();
	REQUIRE_NOTHROW(r.registerIntrinsic(intrinsicNamed("core.memcpy"), Owner::Core));
	REQUIRE_THROWS_AS(r.registerIntrinsic(intrinsicNamed("core.memmove", otherFallback)), RegistrationError);
	REQUIRE_THROWS_AS(r.registerOp(opNamed("core.add")), RegistrationError);
	REQUIRE_THROWS_AS(r.registerType(typeNamed("core.t")), RegistrationError);
	// and the core registers nothing else
	REQUIRE_THROWS_AS(r.registerIntrinsic(intrinsicNamed("simd.x", otherFallback), Owner::Core), RegistrationError);
}

TEST_CASE("names split at the last @", "[registry]") {
	std::string_view name;
	uint32_t version = 0;
	REQUIRE(splitNameVersion("simd.add@3", name, version));
	REQUIRE(name == "simd.add");
	REQUIRE(version == 3);
	REQUIRE(splitNameVersion("simd.vec<f32,8>@12", name, version));
	REQUIRE(name == "simd.vec<f32,8>");
	REQUIRE(splitNameVersion("odd@name@7", name, version));
	REQUIRE(name == "odd@name");
	REQUIRE_FALSE(splitNameVersion("noversion", name, version));
	REQUIRE_FALSE(splitNameVersion("trailing@", name, version));
	REQUIRE_FALSE(splitNameVersion("@1", name, version));
	REQUIRE_FALSE(splitNameVersion("x@12ab", name, version));
	REQUIRE_FALSE(splitNameVersion("x@99999999999", name, version));
}

TEST_CASE("lookups take no lock after the freeze", "[registry]") {
	auto& r = fresh();
	r.registerType(typeNamed("test.t"));
	r.registerOp(opNamed("test.op"));
	r.registerIntrinsic(intrinsicNamed("test.fn"));
	auto beforeFreeze = r.lockAcquisitions();
	r.findType("test.t");
	REQUIRE(r.lockAcquisitions() > beforeFreeze); // before the freeze a lookup takes the mutex
	r.freeze();
	auto locks = r.lockAcquisitions();
	std::atomic<int> found {0};
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&] {
			for (int i = 0; i < 20000; ++i) {
				found += r.findType("test.t").has_value() + r.findOp("test.op").has_value() +
				         r.findIntrinsic("test.fn").has_value() + (r.type(16) != nullptr) + (r.op(256) != nullptr) +
				         (r.intrinsic(0) != nullptr) + (r.typeCount() == 1);
			}
		});
	}
	for (auto& t : threads) {
		t.join();
	}
	REQUIRE(found == 4 * 20000 * 7);
	REQUIRE(r.lockAcquisitions() == locks);
}

TEST_CASE("registration racing the first reader either lands before the freeze or throws", "[registry]") {
	for (int round = 0; round < 50; ++round) {
		auto& r = fresh();
		std::atomic<bool> go {false};
		std::atomic<int> registered {0}, rejected {0};
		std::vector<std::thread> threads;
		for (int t = 0; t < 4; ++t) {
			threads.emplace_back([&, t] {
				while (!go) {
				}
				for (int i = 0; i < 10; ++i) {
					try {
						r.registerType(typeNamed("race.t" + std::to_string(t) + "_" + std::to_string(i)));
						registered++;
					} catch (RegistrationError&) {
						rejected++;
					}
				}
			});
		}
		threads.emplace_back([&] {
			while (!go) {
			}
			r.freeze(); // the first reader
		});
		go = true;
		for (auto& t : threads) {
			t.join();
		}
		REQUIRE(registered + rejected == 40);
		// what was registered before the freeze is exactly what a reader sees
		REQUIRE(r.typeCount() == static_cast<size_t>(registered));
		REQUIRE(r.frozen());
	}
}

#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Parser.hpp"

TEST_CASE("an image load, a text parse or any first reader freezes the registry", "[registry]") {
	auto& r = fresh();
	r.registerType(typeNamed("test.before"));
	REQUIRE_FALSE(r.frozen());
	auto parsed = nautilus::nir::parse("nir 1.0\n");
	REQUIRE(r.frozen());
	REQUIRE_THROWS_AS(r.registerType(typeNamed("test.after")), RegistrationError);

	auto& r2 = fresh();
	REQUIRE_FALSE(r2.frozen());
	std::vector<uint8_t> notAnImage(8, 0);
	auto loaded = nautilus::nir::loadImage(notAnImage); // rejected, but still a first reader
	REQUIRE_FALSE(loaded.ok());
	REQUIRE(r2.frozen());
}

#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <cstring>

namespace {
int32_t addSmall(int8_t a, uint16_t b, bool c, double d, const void* p) {
	return a + b + c + int32_t(d) + (p != nullptr);
}
} // namespace

TEST_CASE("the core registers its memory intrinsics in every binary", "[registry][intrinsic]") {
	ExtensionRegistryTestAccess::resetWithCore();
	auto& r = ExtensionRegistry::instance();
	for (auto name : {"core.memcpy", "core.memmove", "core.memset", "core.memcmp"}) {
		INFO(name);
		REQUIRE(r.findIntrinsic(name).has_value());
	}
	auto* memcpyInfo = r.intrinsic(*r.findIntrinsic("core.memcpy"));
	REQUIRE(memcpyInfo->signature.size() == 4);
	CHECK(memcpyInfo->signature[0] == nautilus::nir::makeTypeWord(TypeId::Ptr));
	CHECK(memcpyInfo->signature[3] == nautilus::nir::makeTypeWord(TypeId::I64));
	CHECK((memcpyInfo->attrs & AttrNoUnwind) != 0);
	CHECK(memcpyInfo->captureThunk == nullptr);
	// a traced invoke of the libc function resolves to the intrinsic
	auto libc = static_cast<void* (*) (void*, const void*, size_t)>(&std::memcpy);
	REQUIRE(r.findIntrinsicByFallback(reinterpret_cast<const void*>(libc)).has_value());
	auto* memcmpInfo = r.intrinsic(*r.findIntrinsic("core.memcmp"));
	CHECK(memcmpInfo->signature[0] == nautilus::nir::makeTypeWord(TypeId::I32, nautilus::nir::ExtKind::Sext));
}

TEST_CASE("an intrinsic that may throw gets a capture thunk and extension kinds", "[registry][intrinsic]") {
	auto& r = fresh();
	auto id = registerIntrinsicFor("demo.add", &addSmall);
	auto* info = r.intrinsic(id);
	using namespace nautilus::nir;
	CHECK(info->signature ==
	      std::vector<uint32_t> {makeTypeWord(TypeId::I32, ExtKind::Sext), makeTypeWord(TypeId::I8, ExtKind::Sext),
	                             makeTypeWord(TypeId::I16, ExtKind::Zext), makeTypeWord(TypeId::Bool, ExtKind::Zext),
	                             makeTypeWord(TypeId::F64), makeTypeWord(TypeId::Ptr)});
	for (auto w : info->signature) {
		CHECK(isValidTypeWord(w));
	}
	CHECK(info->captureThunk != nullptr);
	CHECK((info->attrs & nautilus::ext::AttrNoUnwind) == 0);
}

// M6.4: a plugin asks the operation, not the type, what it does with the sign (06 §4)
TEST_CASE("isUnsignedOp answers from the flags of the operation", "[registry][unsigned]") {
	using namespace nautilus::nir;
	auto inst = [](Op op, uint8_t flags, TypeId type = TypeId::I32) {
		Inst i {};
		i.op = static_cast<uint16_t>(op);
		i.type = static_cast<uint8_t>(type);
		i.flags = flags;
		return i;
	};
	// the core rule and the registry-aware function agree on core operations
	auto unsignedOp = [](const Inst& i) {
		CHECK(isUnsignedCoreOp(i) == nautilus::ext::isUnsignedOp(i));
		return nautilus::ext::isUnsignedOp(i);
	};
	// bit 0 of div, rem and shr
	for (auto op : {Op::Div, Op::Rem, Op::Shr}) {
		CHECK_FALSE(unsignedOp(inst(op, 0)));
		CHECK(unsignedOp(inst(op, 1)));
	}
	// the checked bit of a division is not the sign
	CHECK_FALSE(unsignedOp(inst(Op::Div, 2)));
	CHECK(unsignedOp(inst(Op::Div, 3)));
	// bit 3 of cmp, whatever the predicate
	CHECK_FALSE(unsignedOp(inst(Op::Cmp, 2, TypeId::Bool)));
	CHECK(unsignedOp(inst(Op::Cmp, 2 | 8, TypeId::Bool)));
	// the casts that read their operand as unsigned
	CHECK(unsignedOp(inst(Op::Cast, static_cast<uint8_t>(CastKind::Zext))));
	CHECK(unsignedOp(inst(Op::Cast, static_cast<uint8_t>(CastKind::UiToFp), TypeId::F64)));
	CHECK(unsignedOp(inst(Op::Cast, static_cast<uint8_t>(CastKind::FpToUi))));
	for (auto kind : {CastKind::Sext, CastKind::Trunc, CastKind::SiToFp, CastKind::FpToSi, CastKind::FpExt,
	                  CastKind::FpTrunc, CastKind::Bitcast, CastKind::PtrToInt, CastKind::IntToPtr}) {
		CHECK_FALSE(unsignedOp(inst(Op::Cast, static_cast<uint8_t>(kind))));
	}
	CHECK_FALSE(unsignedOp(inst(Op::Add, 1)));
}

TEST_CASE("an extension operation names the flag bits that select its unsigned form", "[registry][unsigned]") {
	auto& r = fresh();
	auto op = opNamed("demo.udiv");
	op.unsignedFlags = 0x4;
	const auto id = r.registerOp(op);
	auto signedOp = opNamed("demo.add");
	const auto plain = r.registerOp(signedOp);
	nautilus::nir::Inst inst {};
	inst.op = id;
	CHECK_FALSE(isUnsignedOp(inst));
	inst.flags = 0x4;
	CHECK(isUnsignedOp(inst));
	inst.flags = 0x3;
	CHECK_FALSE(isUnsignedOp(inst));
	inst.op = plain;
	inst.flags = 0xFF;
	CHECK_FALSE(isUnsignedOp(inst));
	// core operations answer through the same function
	inst.op = static_cast<uint16_t>(nautilus::nir::Op::Shr);
	inst.flags = 1;
	CHECK(isUnsignedOp(inst));
}
