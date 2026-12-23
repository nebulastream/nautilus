#pragma once

#include "nautilus/options.hpp"
#include <chrono>
#include <functional>
#include <list>
#include <memory>
#include <stdexcept>

namespace nautilus::engine::details {
struct ModuleState;
}

namespace nautilus::compiler {

class Executable;
class CompilationBackendRegistry;
class CompilableFunction;

namespace ir {
class IRGraph;
}

using CompilationUnitID = std::string;

/**
 * @brief Abstract interface for JIT compilers in Nautilus.
 *
 * Implementations provide different compilation strategies (single-tier, tiered, etc.)
 * while presenting a uniform interface to the engine and module system.
 */
class JITCompiler {
public:
	using wrapper_function = std::function<void()>;

	virtual ~JITCompiler() = default;

	/**
	 * @brief Compile a single wrapper function.
	 * @param function The traced wrapper function to compile
	 * @param moduleOptions Per-module options for this compilation (overrides
	 *        of the engine-wide defaults). Defaults to empty.
	 * @return Compiled executable
	 */
	[[nodiscard]] virtual std::unique_ptr<Executable>
	compile(wrapper_function function, const engine::ModuleOptions& moduleOptions = {}) const = 0;

	/**
	 * @brief Compile multiple named functions together as one compilation unit.
	 * @param functions List of named compilable functions to trace and compile together
	 * @param moduleOptions Per-module options for this compilation (overrides
	 *        of the engine-wide defaults). Defaults to empty.
	 * @return Executable containing all compiled functions, accessible by name
	 */
	[[nodiscard]] virtual std::unique_ptr<Executable>
	compile(std::list<CompilableFunction>& functions, const engine::ModuleOptions& moduleOptions = {}) const = 0;

	/**
	 * @brief Compile @p functions and publish the result into @p state.
	 *
	 * Sets @c state->executable to the produced executable. Compilers that
	 * promote in the background (tiered) additionally start an asynchronous
	 * promotion targeting @p state. Passing the module state lets each compile
	 * carry its own IR to its own promotion, so concurrent compile() calls on a
	 * shared engine never share compiler-level state.
	 *
	 * @param functions List of named compilable functions to trace and compile.
	 * @param moduleOptions Per-module options for this compilation.
	 * @param state Module state to populate (and, for tiered compilers, promote).
	 */
	virtual void compileModule(std::list<CompilableFunction>& functions, const engine::ModuleOptions& moduleOptions,
	                           std::shared_ptr<engine::details::ModuleState> state) const = 0;

	/**
	 * @brief Compile the NIR module of a loaded image and publish the result into @p state (`loadModule`, M5.5).
	 *
	 * @p module is the SSA-level `nir::Module` and @p persistence the `persist::Persistence` that describes it, both
	 * type-erased: the public headers do not depend on the NIR library. The result is the same as that of
	 * `compileModule`, without tracing. A compiler that cannot do it throws.
	 */
	virtual void compileLoaded(std::shared_ptr<const void> /*module*/, std::shared_ptr<const void> /*persistence*/,
	                           const engine::ModuleOptions& /*moduleOptions*/,
	                           std::shared_ptr<engine::details::ModuleState> /*state*/) const {
		throw std::runtime_error("this compiler cannot load NIR images");
	}

	/**
	 * @brief Compile a recorded module (the C API) and publish the result into @p state.
	 *
	 * @p module is a pre-SSA `nir::Module`, type-erased as in `compileLoaded`: what tracing produces. From there on the
	 * result is made as by `compileModule`. The module is not changed. A compiler that cannot do it throws.
	 */
	virtual void compileRecorded(std::shared_ptr<const void> /*module*/, const engine::ModuleOptions& /*moduleOptions*/,
	                             std::shared_ptr<engine::details::ModuleState> /*state*/) const {
		throw std::runtime_error("this compiler cannot compile recorded modules");
	}

	/**
	 * @brief Blocks until no background promotion of this compiler is queued or running.
	 *
	 * Compilers that do not promote in the background have nothing to wait for. Returns false if @p timeout passed
	 * first. No lock of the compiler is held while waiting, so compiles on other threads proceed.
	 */
	virtual bool waitForPromotions(std::chrono::milliseconds /*timeout*/ = std::chrono::milliseconds::max()) const {
		return true;
	}

	/**
	 * @brief Get the name of the primary compilation backend.
	 */
	virtual std::string getName() const = 0;

	/**
	 * @brief Get the engine options.
	 */
	virtual const engine::Options& getOptions() const = 0;
};

} // namespace nautilus::compiler
