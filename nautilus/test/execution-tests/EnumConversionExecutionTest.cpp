#include "EnumTestTypes.hpp"
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace nautilus::engine {

using namespace testing;

namespace {

constexpr int CONVERSIONS = 9;

/// Every integer and bool type, widened to 64 bits again so that the results have one type.
template <bool Traced, typename X, typename Out>
void convertAll(const X& x, Out&& out) {
	using Wide = V<Traced, int64_t>;
	out(0, static_cast<Wide>(static_cast<V<Traced, int8_t>>(x)));
	out(1, static_cast<Wide>(static_cast<V<Traced, uint8_t>>(x)));
	out(2, static_cast<Wide>(static_cast<V<Traced, int16_t>>(x)));
	out(3, static_cast<Wide>(static_cast<V<Traced, uint16_t>>(x)));
	out(4, static_cast<Wide>(static_cast<V<Traced, int32_t>>(x)));
	out(5, static_cast<Wide>(static_cast<V<Traced, uint32_t>>(x)));
	out(6, static_cast<Wide>(x));
	out(7, static_cast<Wide>(static_cast<V<Traced, uint64_t>>(x)));
	out(8, static_cast<Wide>(static_cast<V<Traced, bool>>(x)));
}

template <typename E>
void convertKernel(val<const E*> values, val<int64_t*> results, val<double*> doubles, val<float*> floats,
                   val<int32_t> size) {
	// One loop per signedness: LLVM 22.1.8 vectorizes the stores of a sign- and a zero-extended result of one 64-bit
	// value into a shift by 255 that its x86 code generation gets wrong (the IR it is given is right).
	for (static_val<int> parity = 0; parity < 2; ++parity) {
		for (val<int32_t> i = 0; i < size; i = i + 1) {
			val<int64_t*> slot = results + i * CONVERSIONS;
			const val<E> x = values[i];
			convertAll<true>(x, [&](int index, const val<int64_t>& result) {
				if (index % 2 == parity) {
					slot[index] = result;
				}
			});
		}
	}
	for (val<int32_t> i = 0; i < size; i = i + 1) {
		const val<E> x = values[i];
		doubles[i] = static_cast<val<double>>(x);
		floats[i] = static_cast<val<float>>(x);
	}
}

/// The enum from an integer of any width, another enum and a double.
template <typename E>
void convertBackKernel(val<const int64_t*> values, val<E*> results, val<int32_t> size) {
	for (val<int32_t> i = 0; i < size; i = i + 1) {
		val<int64_t> x = values[i];
		val<E*> slot = results + i * 7;
		slot[0] = static_cast<val<E>>(x);
		slot[1] = static_cast<val<E>>(static_cast<val<int8_t>>(x));
		slot[2] = static_cast<val<E>>(static_cast<val<uint16_t>>(x));
		slot[3] = static_cast<val<E>>(static_cast<val<U32>>(x));
		slot[4] = static_cast<val<E>>(static_cast<val<I64>>(x));
		slot[5] = static_cast<val<E>>(values[i]);
		slot[6] = static_cast<val<E>>(static_cast<val<double>>(x & 127));
	}
}

/// Between two other narrow arguments, so that a wrong extension of the argument registers shows too.
template <typename E>
val<int64_t> widenArgument(val<int8_t>, val<E> x, val<bool>) {
	return static_cast<val<int64_t>>(x);
}

template <typename E>
val<E> identity(val<E> x) {
	return x;
}

template <typename E>
auto compile(NautilusEngine& engine) {
	auto module = engine.createModule();
	module.registerFunction("convert", convertKernel<E>);
	module.registerFunction("convertBack", convertBackKernel<E>);
	module.registerFunction("widen", widenArgument<E>);
	module.registerFunction("identity", identity<E>);
	return module.compile();
}

template <typename E>
void checkConversions(CompiledModule& module) {
	const auto values = valuesOf<E>();
	const auto size = static_cast<int32_t>(values.size());
	std::vector<int64_t> expected;
	std::vector<double> expectedDoubles;
	std::vector<float> expectedFloats;
	auto widen = module.getFunction<int64_t(int8_t, E, bool)>("widen");
	auto identityFunction = module.getFunction<E(E)>("identity");
	for (E x : values) {
		convertAll<false>(x, [&](int, int64_t result) { expected.push_back(result); });
		expectedDoubles.push_back(static_cast<double>(x));
		expectedFloats.push_back(static_cast<float>(x));
		CHECK(widen(-1, x, true) == static_cast<int64_t>(x));
		CHECK(identityFunction(x) == x);
	}
	std::vector<int64_t> results(expected.size());
	std::vector<double> doubles(values.size());
	std::vector<float> floats(values.size());
	module.getFunction<void(const E*, int64_t*, double*, float*, int32_t)>("convert")(
	    values.data(), results.data(), doubles.data(), floats.data(), size);
	CHECK(results == expected);
	CHECK(doubles == expectedDoubles);
	CHECK(floats == expectedFloats);

	// the values that do not fit are truncated, except for the enum whose values are those of its enumerators
	std::vector<int64_t> integers {0, 1, 7, 100};
	if constexpr (!std::is_same_v<E, Plain>) {
		integers.insert(integers.end(), {-1, -128, 300, 65535, 65536, INT32_MIN, INT64_MAX, INT64_MIN, 0x123456789});
	}
	std::vector<E> expectedEnums;
	for (int64_t x : integers) {
		expectedEnums.push_back(static_cast<E>(x));
		expectedEnums.push_back(static_cast<E>(static_cast<int8_t>(x)));
		expectedEnums.push_back(static_cast<E>(static_cast<uint16_t>(x)));
		expectedEnums.push_back(static_cast<E>(static_cast<U32>(x)));
		expectedEnums.push_back(static_cast<E>(static_cast<I64>(x)));
		expectedEnums.push_back(static_cast<E>(x));
		// by way of the underlying type, as [expr.static.cast] defines it: Clang and GCC get 7.0 -> enum of bool wrong
		expectedEnums.push_back(static_cast<E>(static_cast<std::underlying_type_t<E>>(static_cast<double>(x & 127))));
	}
	std::vector<E> enums(expectedEnums.size());
	module.getFunction<void(const int64_t*, E*, int32_t)>("convertBack")(integers.data(), enums.data(),
	                                                                     static_cast<int32_t>(integers.size()));
	CHECK(enums == expectedEnums);
}

} // namespace

TEMPLATE_TEST_CASE("Conversions of val<enum>", "[enum]", I8, U8, I16, U16, I32, U32, I64, U64, Flag, Plain, Fixed) {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto module = compile<TestType>(engine);
		checkConversions<TestType>(module);
	});
}

} // namespace nautilus::engine
