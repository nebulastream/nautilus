#pragma once

#include "nautilus/Executable.hpp"
#include "nautilus/common/ExceptionPropagation.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/link/ImportSlots.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/passes/Legalization.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace nautilus::compiler {
class CompilationStatistics;
}
namespace nautilus::link {
class ImportLink;
}

// The backend interface of 0.4 (docs/plans/nautilus-0.4/05-backends.md, M4.0): a backend compiles a legalized SSA-level
// `nir::Module`. The engine reaches it through a `CompilationBackend`, which adds what a compile takes from its unit.
namespace nautilus::compiler::nirbackend {

/// Set by another thread to stop a compile that runs in the background (11-tiered-compilation.md §4.2). A backend
/// checks it at stage boundaries and returns null when it was cancelled.
class CancellationToken {
public:
	void cancel() noexcept {
		cancelled_.store(true, std::memory_order_relaxed);
	}
	[[nodiscard]] bool cancelled() const noexcept {
		return cancelled_.load(std::memory_order_relaxed);
	}

private:
	std::atomic<bool> cancelled_ {false};
};

/// What the host supplies for the parts of a module that are not in it (13 §4.7, §4.8).
struct HostEnvironment {
	/// Resolves a symbol of a `Portable` pointer (mode 1). Null if it is unknown.
	std::function<void*(std::string_view)> resolveSymbol;
	/// The address of runtime binding `index` of the module (13 §4.8). Null if the host supplies none.
	std::function<void*(const nir::Module&, uint32_t)> bindingAddress;
	/// The import slots of the module (13 §4.4.2): an imported callee `c` is called through
	/// `imports->address(module.callees[c].target)`. Null for a module without imports.
	const link::ImportSlots* imports = nullptr;
};

/// The host environment for a compile with @p options of a unit whose import link is @p importLink (null without
/// imports): its import slots; the resolver of the engine for the named pointers (07 §3); and the
/// addresses of the runtime bindings of the options (07 §4).
HostEnvironment hostEnvironmentFor(const link::ImportLink* importLink, const engine::Options& options);

/// Everything a compile receives besides the module.
struct CompileContext {
	const DumpHandler& dumpHandler;
	const engine::Options& options;
	CompilationStatistics* statistics = nullptr;
	/// Null for a synchronous compile.
	const CancellationToken* cancellation = nullptr;
	HostEnvironment host {};
};

/// A native payload, or the reason why there is none: a short stable code for the statistics, then details for a person
/// (`target`, `inlining: ...`).
struct PayloadResult {
	std::shared_ptr<const nir::NativePayload> payload;
	std::string reason;
};

/// The executable of a native payload, or the reason why the payload cannot be used here.
struct LoadedPayload {
	std::unique_ptr<Executable> executable;
	std::string reason;
};

/// How an object that a linker places is tied to the program around it (21-aot.md §4.3).
struct LinkableRequest {
	/// Exported function `f` of the module is the symbol `<prefix>f`.
	std::string prefix;
	/// A symbol that the object refers to, so that linking fails without the library that defines it.
	std::string runtimeVersion;
};

/// An object or a source for another program, or the reason why there is none: `backend`, `target`, `resources`,
/// `inlining`, `embeddedAddress`, `intrinsics` or `exports`.
struct LinkableResult {
	struct Undefined {
		std::string name;
		/// `Pointer` for a name of the module, `Binding`, `Intrinsic`, `RuntimeHelper` or `SystemSymbol`.
		nir::ImportClass cls;
	};
	std::vector<uint8_t> object;
	/// Instead of the object: C++ for the compiler of the application, from the backend `cpp`.
	std::string source;
	/// What the linker has to find, sorted by name.
	std::vector<Undefined> undefined;
	std::string triple;
	std::string cpu;
	std::string features;
	std::string reason;
	/// For `intrinsics`: those whose fallback the code would have to call, which has no link name. For `exports`: the
	/// symbols of exported functions that are those of the C library or the runtime.
	std::vector<std::string> names;
};

class NirBackend {
public:
	/// Compiles `module`, which must be a valid SSA-level module; the executable keeps the shared module alive. Returns
	/// null if `context.cancellation` was set.
	virtual std::unique_ptr<Executable> compile(std::shared_ptr<const nir::Module> module,
	                                            const CompileContext& context) const = 0;

	/// Compiles `module` into a payload for `engine.mlir.targetCpu` (07-serialization.md §2.1): one relocatable object
	/// that holds no address of this process. The module has no imports, and the indices of the payload's import table
	/// are those of its tables. Gives a reason and no payload if the backend, this platform or this module does not
	/// allow one, and `cancelled` if the compile was cancelled; a compile error throws, as in `compile`.
	[[nodiscard]] virtual PayloadResult compilePayload(const std::shared_ptr<const nir::Module>& module,
	                                                   const CompileContext& context) const;

	/// Compiles `module`, which has no imports and no raw address, into an object for the linker of a program that
	/// has no engine. A name of a `pointers` entry is the symbol that the object refers to; for a binding it is
	/// `runtime_binding::symbolName`.
	[[nodiscard]] virtual LinkableResult compileLinkable(const std::shared_ptr<const nir::Module>& module,
	                                                     const LinkableRequest& request,
	                                                     const CompileContext& context) const;

	/// What a payload for `options` is compiled for, as text: LLVM version, triple, data layout, CPU and features.
	/// Equal texts mean that one payload serves both. Empty if the backend makes no payloads here.
	[[nodiscard]] virtual std::string payloadTarget(const engine::Options& options) const;

	/// What the code of a payload takes from the native function at each of `addresses` besides its address, which the
	/// payload imports: nothing (an empty text), something that has no name (`*`: a handler that expands calls of the
	/// function, say), or something that the text identifies in every process, such as the bitcode that is inlined.
	/// Two modules that differ only in native functions with equal texts other than `*` have the same payload.
	[[nodiscard]] virtual std::vector<std::string> payloadDependence(const std::vector<void*>& addresses,
	                                                                 const engine::Options& options) const;

	/// Links `payload`, which was compiled from an equal module, into this process. Checks everything that 07 §2.2 asks
	/// of the payload itself (versions, target, CPU features, sections, relocations, imports) before any of it can run.
	/// Never throws for a payload that does not fit: it gives the reason, and the caller compiles the module.
	[[nodiscard]] virtual LoadedPayload loadPayload(const std::shared_ptr<const nir::Module>& module,
	                                                const nir::NativePayload& payload,
	                                                const CompileContext& context) const;

	virtual ~NirBackend();
};

class NirBackendRegistry {
public:
	static NirBackendRegistry& instance();
	void registerBackend(const std::string& name, std::unique_ptr<NirBackend> backend);
	[[nodiscard]] const NirBackend* find(const std::string& name) const;

private:
	NirBackendRegistry();
	std::map<std::string, std::unique_ptr<NirBackend>> backends_;
};

namespace detail {
std::shared_ptr<const nir::Module> legalize(std::shared_ptr<const nir::Module> module, const CompileContext& context,
                                            passes::ExtensionTarget target, std::string_view enableIntrinsicsOption);
}

/// What a backend compiles instead of @p module: the module without the extension types and operations that @p target
/// does not support (04 §3.3). It is @p module itself when it has none, which costs one pass over its instructions.
/// Without the option @p enableIntrinsicsOption of the backend (if it has one), its handlers are not used.
inline std::shared_ptr<const nir::Module> legalizeExtensions(std::shared_ptr<const nir::Module> module,
                                                             const CompileContext& context,
                                                             passes::ExtensionTarget (*target)() = nullptr,
                                                             std::string_view enableIntrinsicsOption = {}) {
	if (!passes::usesExtensions(*module)) [[likely]] {
		return module;
	}
	return detail::legalize(std::move(module), context, target != nullptr ? target() : passes::ExtensionTarget {},
	                        enableIntrinsicsOption);
}

/// The address a `pointers` entry denotes in this process (13 §4.7): the recorded address (mode 0) or the host's
/// resolution of the symbol (mode 1), or the load bias of the ELF object with the build id plus the offset (mode 2).
/// Throws for an entry that does not resolve.
void* resolvePointer(const nir::Module& module, uint32_t pointerIndex, const HostEnvironment& host);

/// What the stack slots of one function may take together, unless a backend can do less. The backends compute the
/// layout of a frame in 32 bits: a larger frame would wrap around to a small one.
inline constexpr uint64_t MAX_STACK_SLOT_BYTES = uint64_t {1} << 30;
/// Throws NotImplementedException for `backend` if the stack slots `allocas` of a function take more than `limit`.
void checkStackSlots(std::span<const nir::AllocaRecord> allocas, const char* backend,
                     uint64_t limit = MAX_STACK_SLOT_BYTES);

} // namespace nautilus::compiler::nirbackend
