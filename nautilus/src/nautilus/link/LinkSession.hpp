#pragma once

#include "nautilus/Module.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include <memory>

namespace nautilus::nir {
class Module;
}

namespace nautilus::link {

/// The compilation pipeline's side of a `LinkSession` (the session is the C++ front end's side: it is created by
/// `NautilusModule::compile` and current on the compiling thread).
///
/// After the SSA module of the compile exists, the pipeline hands it to the session: the module takes the session's
/// name and the guarantees its exports declare, its imports are resolved against the registry (§4.4.2), and the result
/// is the link whose slots the backends call through. The module the pipeline then compiles is the one `commit`
/// registers.
std::shared_ptr<const ImportLink> prepareModule(engine::details::LinkSession& session, nir::Module& ssa);

/// The module that was compiled, shared with the backends, which the registry keeps for inlining and hashing.
void noteCompiledModule(engine::details::LinkSession& session, std::shared_ptr<const nir::Module> module);

/// The link handle of the module this session compiles, and what the module declared (08-caching.md, the L1 key).
std::shared_ptr<ModuleHandle> handleOf(engine::details::LinkSession& session);
const std::string& nameOf(engine::details::LinkSession& session);
const std::vector<engine::details::ExportDeclaration>& exportsOf(engine::details::LinkSession& session);
const std::vector<engine::details::ImportDeclaration>& importsOf(engine::details::LinkSession& session);
/// The registered module @p name that an import of the session refers to, or null.
std::shared_ptr<ModuleHandle> exporterOf(engine::details::LinkSession& session, const std::string& name);

} // namespace nautilus::link
