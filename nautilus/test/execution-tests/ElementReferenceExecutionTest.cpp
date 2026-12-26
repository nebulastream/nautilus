#include "ElementReferenceBodies.hpp"
#include <cstdint>
#include <type_traits>
#include <utility>

namespace nautilus::engine {

namespace {

// ---- result types ---------------------------------------------------------------------------------------------------

/// `element OP value`, `value OP element` and `element OP element` have the type of `value OP value`.
#define SAME_TYPE_AS_VALUES(OP)                                                                                        \
	std::is_same_v<decltype(std::declval<val<L&>>() OP std::declval<val<R>>()),                                        \
	               decltype(std::declval<val<L>>() OP std::declval<val<R>>())>&&                                       \
	    std::is_same_v<decltype(std::declval<val<L>>() OP std::declval<const val<R&>&>()),                             \
	                   decltype(std::declval<val<L>>() OP std::declval<val<R>>())>&&                                   \
	        std::is_same_v<decltype(std::declval<const val<const L&>&>() OP std::declval<val<R&>>()),                  \
	                       decltype(std::declval<val<L>>() OP std::declval<val<R>>())>&&                               \
	            std::is_same_v<decltype(std::declval<val<L&>>() OP std::declval<R>()),                                 \
	                           decltype(std::declval<val<L>>() OP std::declval<val<R>>())>&&                           \
	                std::is_same_v<decltype(std::declval<L>() OP std::declval<val<R&>>()),                             \
	                               decltype(std::declval<val<L>>() OP std::declval<val<R>>())>

template <typename L, typename R>
constexpr bool typesMatch() {
	bool match = SAME_TYPE_AS_VALUES(+) && SAME_TYPE_AS_VALUES(-) && SAME_TYPE_AS_VALUES(*) && SAME_TYPE_AS_VALUES(/) &&
	             SAME_TYPE_AS_VALUES(==) && SAME_TYPE_AS_VALUES(!=) && SAME_TYPE_AS_VALUES(<) &&
	             SAME_TYPE_AS_VALUES(<=) && SAME_TYPE_AS_VALUES(>) && SAME_TYPE_AS_VALUES(>=);
	if constexpr (std::is_integral_v<L> && std::is_integral_v<R>) {
		match = match && SAME_TYPE_AS_VALUES(%) && SAME_TYPE_AS_VALUES(&) && SAME_TYPE_AS_VALUES(|) &&
		        SAME_TYPE_AS_VALUES(^) && SAME_TYPE_AS_VALUES(<<) && SAME_TYPE_AS_VALUES(>>);
	}
	return match;
}
template <typename L, typename... Rs>
constexpr bool typesMatchAll() {
	return (typesMatch<L, Rs>() && ...);
}
template <typename... Ts>
constexpr bool allTypesMatch() {
	return (typesMatchAll<Ts, Ts...>() && ...);
}
static_assert(allTypesMatch<int8_t, uint8_t, uint16_t, int32_t, uint32_t, int64_t, float, double>());

template <typename... Ts>
constexpr bool unaryTypesMatch() {
	return (std::is_same_v<decltype(-std::declval<const val<Ts&>&>()), val<decltype(-std::declval<Ts>())>> && ...) &&
	       (std::is_same_v<decltype(+std::declval<val<const Ts&>>()), val<decltype(+std::declval<Ts>())>> && ...) &&
	       (std::is_same_v<decltype(!std::declval<val<Ts&>>()), val<bool>> && ...);
}
static_assert(unaryTypesMatch<int8_t, uint8_t, uint16_t, int32_t, uint32_t, int64_t, float, double>());
static_assert(std::is_same_v<decltype(~std::declval<val<uint8_t&>>()), val<int>>);
static_assert(std::is_same_v<decltype(~std::declval<val<uint64_t&>>()), val<uint64_t>>);

} // namespace

TEMPLATE_TEST_CASE("Elements: reading operators, integers up to 32 bits", "[element]", int8_t, uint8_t, int16_t,
                   uint16_t, int32_t, uint32_t) {
	checkReads<TestType>();
}

} // namespace nautilus::engine
