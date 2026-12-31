#pragma once

#include "nautilus/Module.hpp"
#include "nautilus/Symbols.hpp"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

/**
 * @file Emit.hpp
 * @brief Compiles a module ahead of time (docs/plans/nautilus-0.4/21-aot.md): an object for the linker and a C header.
 *
 * A program that links the object calls its functions like any C function and needs neither an engine nor LLVM, only
 * the small library `nautilus-rt`:
 *
 * @code
 *   engine::NautilusEngine engine;
 *   engine.setSymbolNamer(aot::linkSymbolNamer()); // both before the first compile
 *   engine.setSymbolResolver(dlSymbolResolver());
 *   auto module = engine.createModule("kernels");
 *   module.registerFunction("sum", sum);
 *   aot::emit(module.compile()).writeTo("kernels"); // kernels.o and kernels.h, with `kernels_sum`
 * @endcode
 */
namespace nautilus::aot {

/// Names an address by its link symbol, for the engine of a program that emits objects
/// (`NautilusEngine::setSymbolNamer`): what a traced function calls becomes a symbol that the object refers to. The
/// program has to export its own functions (`-rdynamic`, in CMake `ENABLE_EXPORTS`). A `static` function and a lambda
/// have no link symbol. The engine compiles the module for itself too, and finds what it named with
/// `dlSymbolResolver()` (`NautilusEngine::setSymbolResolver`).
SymbolNamer linkSymbolNamer();

struct EmitOptions {
	/// Exported function `f` becomes the symbol `<prefix>f`. By default the name of the module and an underscore, or
	/// nothing for a module without a name.
	std::optional<std::string> prefix = {};
	/// `generic` (the baseline of the architecture), `host`, or the name of a CPU as LLVM knows it.
	std::string targetCpu = "generic";
	/// Where the emitted functions get the addresses of the runtime bindings (`RuntimeBindings`) of the module from.
	enum class Bindings : uint8_t {
		/// From their caller: every function has a first parameter more, a pointer to a struct with an address for each
		/// binding, which the header declares as `<prefix>bindings`. Calls with different structs are independent.
		Context,
		/// From the linker: each binding is an object that the application defines, once per program. The header has a
		/// macro `<prefix>binding_<identity>` for its symbol. The functions have the parameters they were traced with.
		Symbols,
	};
	Bindings bindings = Bindings::Context;
	enum class Output : uint8_t {
		/// A relocatable object, from the MLIR backend.
		Object,
		/// C++ source, from the `cpp` backend, for the compiler of the application: Clang or GCC, for any target with
		/// 64-bit pointers on which the traced types have the layout that they have here. `targetCpu` has no meaning.
		/// Clang has to get the flag `-fno-finite-loops`, unless every loop ends or has a side effect.
		Source,
	};
	Output output = Output::Object;
};

/// Something the object refers to and the program that links it has to provide.
struct RequiredSymbol {
	enum class Provider : uint8_t {
		Application, ///< a function or object that the traced code names
		Runtime,     ///< `nautilus-rt`, or the runtime library of a plugin (`library`)
		System,      ///< the C or C++ runtime, libm or the compiler's runtime library
	};
	std::string name;
	Provider provider;
	/// The C types that a function of the application is called with, such as `uint32_t (void*, int64_t)`; several,
	/// with
	/// `; ` between them, if the calls differ. Empty for what is only used by its address, and for the other providers.
	std::string signature;
	/// For `Runtime`: the library, such as `nautilus-std-rt`.
	std::string library;
};

struct Emitted {
	/// Empty with `Output::Source`.
	std::vector<uint8_t> object;
	/// Empty with `Output::Object`.
	std::string source;
	/// Declares every exported function. An enum is its integer type there; call the function as it is declared, since
	/// compilers disagree on how a narrow enum is passed.
	std::string header;
	/// Sorted by name.
	std::vector<RequiredSymbol> requiredSymbols;

	/// Writes `<stem>.o` or `<stem>.cpp`, and `<stem>.h`. Throws `RuntimeException` if a file cannot be written.
	void writeTo(const std::filesystem::path& stem) const;
};

/// Why a module cannot be compiled ahead of time.
struct Diagnostic {
	/// A code of the family `NAUT-A` (docs/diagnostics.md).
	std::string code;
	std::string message;
	/// What to change; may be empty.
	std::string hint;
};

/// The module cannot be compiled ahead of time.
class EmitError : public std::runtime_error {
public:
	/// @p diagnostics must not be empty.
	explicit EmitError(std::vector<Diagnostic> diagnostics);
	/// The code of the first diagnostic.
	[[nodiscard]] const std::string& code() const noexcept {
		return diagnostics_.front().code;
	}
	/// Everything that was found, not only the first.
	[[nodiscard]] const std::vector<Diagnostic>& diagnostics() const noexcept {
		return diagnostics_;
	}

private:
	std::vector<Diagnostic> diagnostics_;
};

/**
 * @brief Compiles @p module into an object (or C++ source, `EmitOptions::output`) with a C function for each function
 * it exports, and the header for them.
 *
 * The object is compiled from the module itself with its options, whatever backend it runs on. Equal modules and
 * options give equal bytes. An exception that a called function throws reaches the caller of the emitted one.
 *
 * @throws EmitError if something in the module is valid in this process only, or has no link name
 * @throws RuntimeException if the module cannot be compiled for another reason
 */
Emitted emit(const engine::CompiledModule& module, const EmitOptions& options = {});

/**
 * @brief The same for an image or artifact that `saveModule` or `saveArtifact` wrote, in this or in another process.
 *
 * The names in the image are taken for link symbols; none of them has to exist in this process.
 *
 * @throws ImageError if the image is not valid
 */
Emitted emit(std::span<const uint8_t> image, const EmitOptions& options = {});

} // namespace nautilus::aot
