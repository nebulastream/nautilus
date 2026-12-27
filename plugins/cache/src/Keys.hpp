#pragma once

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/nir/Hash.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include <list>
#include <optional>
#include <string>
#include <vector>

/// The keys of the caches (docs/plans/nautilus-0.4/08-caching.md §2).
namespace nautilus::cache::detail {

/// Replaces the deprecated aliases (`engine.Blob.CacheDir`, `engine.Blob.CacheKey`) by the options they stand for.
/// Throws `std::invalid_argument` if one contradicts its option or a cache option has a value of the wrong type.
template <class OptionsType>
OptionsType normalized(const OptionsType& options);

/// The options of a module as the keys need them.
struct OptionsKey {
	/// Throws `std::invalid_argument` if an option has a value of the wrong type.
	explicit OptionsKey(const engine::Options& options);

	std::vector<uint8_t> affectingCode; ///< the options block of the structural hash (`encodeOptionsBlock`)
	std::vector<uint8_t> application;   ///< the options that Nautilus does not know
};

/// The options that are set, without `engine.cache.key`: options with the same text have the same `OptionsKey`.
std::string textOf(const engine::Options& options);

/// The L1 key. Read before tracing: it covers the build of the code that is traced, the caller's key, the
/// code-affecting and the application options, the signatures of the exports and, for every import, the exporter's
/// code. Nothing if the build cannot be told, a function has no known signature or an exporter keeps no NIR; the module
/// is then not looked up.
std::optional<nir::Hash128> semanticKey(const std::string& callerKey, const OptionsKey& options,
                                        const std::list<compiler::CompilableFunction>& functions);

/// The L0 key: the module as it is in memory, with raw addresses, by its structural hash @p structure, the backends of
/// its tiers, and the names and addresses of its bindings, which the code contains.
nir::Hash128 inProcessKey(const nir::Module& module, const nir::Hash128& structure,
                          const engine::ModuleOptions& options, const std::string& tier0, const std::string& tier1);

/// The L2 key: the structure of the self-contained module, the backend and what it compiles for.
nir::Hash128 structuralKey(const nir::Hash128& structure, const std::string& backend, const std::string& target);

} // namespace nautilus::cache::detail
