#include "EnumTestTypes.hpp"
#include "ProgramTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_func.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <stdexcept>
#include <type_traits>

namespace nautilus::engine {

using namespace testing;

namespace {

/// The next value, wrapping: every value of the argument and of the result matters.
template <typename E>
E next(E x) noexcept {
	using U = std::underlying_type_t<E>;
	return static_cast<E>(static_cast<U>(static_cast<std::make_unsigned_t<U>>(x) + 1U));
}

template <typename E>
E nextOrThrow(E x, bool fail) {
	if (fail) {
		throw std::runtime_error("no next value");
	}
	return next(x);
}

template <typename E>
void storeWide(int64_t* target, E x) {
	*target = static_cast<int64_t>(x);
}

template <typename E>
val<E> chooseEnum(val<E> x, val<E> y, val<bool> first) {
	if (first) {
		return x;
	}
	return y;
}

template <typename E>
void callKernel(val<E> x, val<bool> fail, val<E*> results, val<int64_t*> wide) {
	static auto choose = NautilusFunction {"chooseEnum", chooseEnum<E>};
	static auto constant = NautilusFunction {"constantEnum", +[]() -> val<E> { return Constant<E>; }};
	val<E> following = invoke(next<E>, x);
	results[0] = following;
	// the result of a call is widened by the caller
	wide[0] = static_cast<val<int64_t>>(following);
	invoke(storeWide<E>, wide + 1, x);
	invoke(storeWide<E>, wide + 2, val<E>(Constant<E>));
	invoke(storeWide<E>, wide + 3, results[0]);
	results[1] = choose(x, following, fail);
	results[2] = choose(results[0], x, !fail);
	results[3] = constant();
	wide[4] = static_cast<val<int64_t>>(choose(x, following, !fail));
	val<E (*)(E)> pointer = make_fn_val(+[](E value) { return next(next(value)); });
	results[4] = pointer(x);
	auto compiled = choose.getFuncPtr();
	results[5] = static_cast<val<E>>(compiled(static_cast<val<std::underlying_type_t<E>>>(x),
	                                          static_cast<val<std::underlying_type_t<E>>>(following), !fail));
	results[6] = invoke(nextOrThrow<E>, x, fail);
}

} // namespace

TEMPLATE_TEST_CASE("Calls with val<enum> arguments and results", "[enum]", I8, U8, I16, U16, I32, U32, I64, U64) {
	using E = TestType;
	testing::forEachStage(
	    [](testing::Stage& stage) {
		    auto function = stage.registerFunction(callKernel<E>);
		    for (E x : valuesOf<E>()) {
			    std::array<E, 7> results {};
			    std::array<int64_t, 5> wide {};
			    function(x, false, results.data(), wide.data());
			    const E n = next(x);
			    CHECK(results == std::array<E, 7> {n, n, n, Constant<E>, next(n), x, n});
			    CHECK(wide == std::array<int64_t, 5> {static_cast<int64_t>(n), static_cast<int64_t>(x),
			                                          static_cast<int64_t>(Constant<E>), static_cast<int64_t>(n),
			                                          static_cast<int64_t>(x)});
		    }
		    std::array<E, 7> results {};
		    std::array<int64_t, 5> wide {};
		    CHECK_THROWS_AS(function(E(0), true, results.data(), wide.data()), std::runtime_error);
	    },
	    {.evaluator = false}); // which has no address for a NautilusFunction
}

} // namespace nautilus::engine
