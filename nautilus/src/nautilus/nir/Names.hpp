#pragma once

#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Records.hpp"
#include "nautilus/nir/Types.hpp"
#include <array>
#include <string_view>

/// The names of the text form (13-nir-spec.md §9) that more than one place needs: the printer and the parser, and what
/// describes a signature or reserves the words. Each table is indexed by the value of its enum.
namespace nautilus::nir {

/// The core types, by `TypeId`.
inline constexpr std::array<std::string_view, 9> CORE_TYPE_NAMES = {"void", "bool", "i8",  "i16", "i32",
                                                                    "i64",  "f32",  "f64", "ptr"};
static_assert(static_cast<size_t>(TypeId::Ptr) + 1 == CORE_TYPE_NAMES.size());

/// The kinds of a `cast`, by `CastKind`.
inline constexpr std::array<std::string_view, 12> CAST_KIND_NAMES = {"sext",    "zext",    "trunc",    "sitofp",
                                                                     "uitofp",  "fptosi",  "fptoui",   "fpext",
                                                                     "fptrunc", "bitcast", "ptrtoint", "inttoptr"};
static_assert(static_cast<size_t>(CastKind::IntToPtr) + 1 == CAST_KIND_NAMES.size());

/// The predicates of a `cmp`, by `CmpPredicate`.
inline constexpr std::array<std::string_view, 6> CMP_PREDICATE_NAMES = {"eq", "ne", "lt", "le", "gt", "ge"};
static_assert(CMP_GE + 1 == CMP_PREDICATE_NAMES.size());

/// The attributes of a callee or a function (`attrs(…)`, §4.6.2): entry k names bit k. The last one, `declared`, is
/// not a guarantee: it marks those that a user stated.
inline constexpr std::array<std::string_view, 7> ATTRIBUTE_NAMES = {
    "noArgRead", "noArgWrite", "noOtherRead", "noOtherWrite", "noUnwind", "willReturn", "declared"};
static_assert(AttrNoArgRead == 1u << 0 && AttrWillReturn == 1u << 5 && AttrDeclared == 1u << 6);

} // namespace nautilus::nir
