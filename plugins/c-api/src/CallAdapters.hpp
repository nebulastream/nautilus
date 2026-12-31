#pragma once

#include "CApiInternal.hpp"

namespace nautilus::capi {

/// The signature of every adapter, the result first: `void(ptr, ptr)`.
const std::vector<nir::TypeWord>& adapterSignature();
/// Lets @p import, which has this signature, throw: its thunks are functions for one signature.
void setAdapterThunks(engine::details::ImportDeclaration& import);

/// @p module, which is at the SSA level, with an adapter for every exported function. The adapters that a module of the
/// C API has already are used; if others are missing, they are added to a copy. Functions with an extension type in
/// their signature are left out. The imports of the result are those of the module.
SealedModule makeCallable(std::shared_ptr<const nir::Module> module);

/// Makes the adapters of @p module internal, so that nothing outside of it sees them.
void hideAdapters(nir::Module& module);

} // namespace nautilus::capi
