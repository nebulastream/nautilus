#pragma once

#include "nautilus/api/c/CApiInternal.hpp"

namespace nautilus::capi {

/// An SSA-level module with an adapter for every exported function, and what `nautilus_executable_call` knows of them.
struct CallableModule {
	std::shared_ptr<const nir::Module> nir;
	ByName<ExportedFunction> functions;
};

/// Finds the adapters of @p module, which a module saved through the C API has, and adds those that are missing to a
/// copy of it. Functions with an extension type in their signature are left out.
CallableModule makeCallable(std::shared_ptr<const nir::Module> module);

/// The exported functions of @p module by the names of their adapters, for those that have one.
std::unordered_map<std::string, uint32_t> findAdapters(const nir::Module& module);

} // namespace nautilus::capi
