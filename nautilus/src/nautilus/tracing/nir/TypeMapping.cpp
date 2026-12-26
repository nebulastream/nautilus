#include "nautilus/tracing/nir/TypeMapping.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"

namespace nautilus::tracing::nirtrace {

namespace nir = ::nautilus::nir;

TypeInfo extensionTypeInfo(Type type) {
	if (isExtensionType(type)) {
		return {static_cast<nir::TypeId>(type), false, false};
	}
	throw RuntimeException("unknown type of a traced value");
}

nir::TypeWord typeWord(Type type) {
	auto info = typeInfo(type);
	switch (info.id) {
	case nir::TypeId::Bool:
		return nir::makeTypeWord(info.id, nir::ExtKind::Zext);
	case nir::TypeId::I8:
	case nir::TypeId::I16:
	case nir::TypeId::I32:
		return nir::makeTypeWord(info.id, info.isSigned ? nir::ExtKind::Sext : nir::ExtKind::Zext);
	default:
		return nir::makeTypeWord(info.id);
	}
}

} // namespace nautilus::tracing::nirtrace
