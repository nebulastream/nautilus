#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/tracing/Types.hpp"
#include <iterator>

/// The types of the tracing interface in NIR (docs/plans/nautilus-0.4/01-tracing-frontend.md §6). This namespace is not
/// `nautilus::tracing::nir` so that `nir::` keeps meaning the IR library.
namespace nautilus::tracing::nirtrace {

/// What `Type` means in NIR: the width of the type and, where an operation depends on it, the signedness.
struct TypeInfo {
	::nautilus::nir::TypeId id;
	bool isSigned;
	bool isFloat;
};
TypeInfo extensionTypeInfo(Type type); // throws for a value that is no type
inline TypeInfo typeInfo(Type type) {
	using ::nautilus::nir::TypeId;
	// in the order of `Type`; a table, since the tracer asks for every operation
	static constexpr TypeInfo core[] = {
	    {TypeId::Void, false, false}, // v
	    {TypeId::Bool, false, false}, // b
	    {TypeId::I8, true, false},    // i8
	    {TypeId::I16, true, false},   // i16
	    {TypeId::I32, true, false},   // i32
	    {TypeId::I64, true, false},   // i64
	    {TypeId::I8, false, false},   // ui8
	    {TypeId::I16, false, false},  // ui16
	    {TypeId::I32, false, false},  // ui32
	    {TypeId::I64, false, false},  // ui64
	    {TypeId::F32, false, true},   // f32
	    {TypeId::F64, false, true},   // f64
	    {TypeId::Ptr, false, false},  // ptr
	};
	static_assert(std::size(core) == static_cast<size_t>(Type::ptr) + 1);
	const auto index = static_cast<size_t>(type);
	return index < std::size(core) ? core[index] : extensionTypeInfo(type);
}

/// The type word of `type` at a native boundary (13 §4.5.1): narrow integers carry the extension their signedness
/// implies.
::nautilus::nir::TypeWord typeWord(Type type);

} // namespace nautilus::tracing::nirtrace
