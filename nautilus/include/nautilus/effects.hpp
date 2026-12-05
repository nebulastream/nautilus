#pragma once

#include "nautilus/common/FunctionAttributes.hpp"
#include <type_traits>

/// Declarations of what a callee does, for `invoke<...>(fn, args...)` and `function<...>(fn)`
/// (docs/plans/nautilus-0.4/06-semantics.md §3). A declaration is a promise: the optimizer relies on it, and a
/// callee that breaks it is undefined behavior, which `engine.checkDeclarations` finds. The default stays as in 0.3:
/// a callee that is not `noexcept` may throw, and every call may read and write any memory.
///
///     invoke<no_throw>(&hash, x);            // never throws: no exception handling at the call site
///     invoke<pure, no_throw>(&lookup, x);    // merged with an equal call, hoisted out of loops, dropped if unused
///     invoke<readonly, no_throw>(&size, p);  // merged while no write lies between the calls
namespace nautilus {

/// The callee never throws. For a function that is not `noexcept` this is the way to say so; a `noexcept` function
/// type says it already.
struct no_throw {};
/// The callee reads and writes no memory and has no other side effect, and returns. Implies `willReturn`; it does not
/// imply `no_throw`, so a call is merged only together with it.
struct pure {};
/// The callee writes no memory, may read, and returns. Implies `willReturn`.
struct readonly {};
/// The callee reads no memory and may write.
struct write_only {};
/// The callee touches only memory reachable through its pointer arguments: no globals, and nothing behind other
/// pointers. Combine with `readonly` or `write_only`.
struct arg_mem_only {};

namespace detail {

template <typename T>
inline constexpr bool is_declaration_v = std::is_same_v<T, no_throw> || std::is_same_v<T, pure> ||
                                         std::is_same_v<T, readonly> || std::is_same_v<T, write_only> ||
                                         std::is_same_v<T, arg_mem_only>;

template <typename Declaration>
constexpr void applyDeclaration(FunctionAttributes& attributes) {
	const bool noRead = attributes.modRefInfo == ModRefInfo::NoModRef || attributes.modRefInfo == ModRefInfo::Mod;
	const bool noWrite = attributes.modRefInfo == ModRefInfo::NoModRef || attributes.modRefInfo == ModRefInfo::Ref;
	auto memory = [&](bool noReadNow, bool noWriteNow) {
		attributes.modRefInfo = noReadNow ? (noWriteNow ? ModRefInfo::NoModRef : ModRefInfo::Mod)
		                                  : (noWriteNow ? ModRefInfo::Ref : ModRefInfo::ModRef);
	};
	if constexpr (std::is_same_v<Declaration, no_throw>) {
		attributes.noUnwind = true;
	} else if constexpr (std::is_same_v<Declaration, pure>) {
		memory(true, true);
	} else if constexpr (std::is_same_v<Declaration, readonly>) {
		memory(noRead, true);
	} else if constexpr (std::is_same_v<Declaration, write_only>) {
		memory(true, noWrite);
	} else if constexpr (std::is_same_v<Declaration, arg_mem_only>) {
		attributes.argMemOnly = true;
	}
}

} // namespace detail

/// The attributes the declarations state, marked as declared. `pure` and `readonly` give `willReturn` as well.
template <typename... Declarations>
constexpr FunctionAttributes declare() {
	static_assert((detail::is_declaration_v<Declarations> && ...),
	              "declare<...> takes no_throw, pure, readonly, write_only and arg_mem_only");
	FunctionAttributes attributes;
	(detail::applyDeclaration<Declarations>(attributes), ...);
	attributes.declared = true;
	attributes.willReturn = attributes.modRefInfo == ModRefInfo::NoModRef || attributes.modRefInfo == ModRefInfo::Ref;
	return attributes;
}

} // namespace nautilus
