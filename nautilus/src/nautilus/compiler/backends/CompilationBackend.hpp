#pragma once
#include "nautilus/common/ExceptionPropagation.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/options.hpp"
#include <map>
#include <memory>

namespace nautilus::compiler {
class Executable;
class CompilationStatistics;
struct CompilationUnit;
namespace nirbackend {
class CancellationToken;
}

/**
 * @brief The compilation backend, compiles a NIR module to an executable.
 */
class CompilationBackend {
public:
	/**
	 * @brief Compiles the NIR module of @p unit to an executable.
	 *
	 * @param unit        What the front end made (or a pass of this compile).
	 * @param dumpHandler Handler for backend-specific dump artefacts.
	 * @param options     Engine options.
	 * @param statistics  Optional statistics sink; may be @c nullptr. When
	 *                    non-null, backends record per-phase timings and
	 *                    backend-specific metrics (e.g. code size) under
	 *                    backend-scoped keys.
	 * @param cancellation Set by another thread to stop a compile that runs in the background (a promotion,
	 *                    11-tiered-compilation.md §4.2); null for a synchronous compile. A backend checks it at
	 *                    stage boundaries and returns null when it was cancelled.
	 * @return the executable; null only if the compile was cancelled
	 */
	virtual std::unique_ptr<Executable> compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
	                                            const engine::Options& options,
	                                            CompilationStatistics* statistics = nullptr,
	                                            const nirbackend::CancellationToken* cancellation = nullptr) const = 0;

	[[nodiscard]] virtual ExceptionPropagationMode getExceptionPropagationMode() const {
		return ExceptionPropagationMode::NativeUnwind;
	}

	virtual ~CompilationBackend();
};

class CompilationBackendRegistry {
public:
	static CompilationBackendRegistry* getInstance();
	void registerBackend(const std::string& name, std::unique_ptr<CompilationBackend> backend);
	const CompilationBackend* getBackend(const std::string& name) const;
	/// Returns true if a backend with the given name is registered.
	bool hasBackend(const std::string& name) const;
	/// Returns the name of the first available backend, or empty string if none.
	std::string getDefaultBackendName() const;

private:
	CompilationBackendRegistry();
	std::map<std::string, std::unique_ptr<CompilationBackend>> items =
	    std::map<std::string, std::unique_ptr<CompilationBackend>>();
};

} // namespace nautilus::compiler
