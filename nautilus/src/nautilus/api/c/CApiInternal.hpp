#pragma once

// Internals shared by the translation units of the C API (docs/c-api.md). Not installed.

#include "nautilus/Module.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/common.h"
#include "nautilus/c/engine.h"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/tracing/nir/ModuleRecorder.hpp"
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace nautilus::capi {

/// What a caller needs to know to call an exported function.
struct ExportedFunction {
	NautilusType result;
	std::vector<NautilusType> parameters;
	/// The adapter that `nautilus_executable_call` goes through: `void(const NautilusScalar* arguments, void* result)`.
	std::string adapter;
	/// Whether an I64 stands for a U64 as well: the function comes from NIR, which does not tell them apart.
	bool anySign = false;
};

struct NameHash {
	using is_transparent = void;
	std::size_t operator()(std::string_view name) const noexcept {
		return std::hash<std::string_view> {}(name);
	}
};
template <typename T>
using ByName = std::unordered_map<std::string, T, NameHash, std::equal_to<>>;

/// A module that is recorded to the end: immutable, and shared with the executables made from it.
struct SealedModule {
	std::shared_ptr<const nir::Module> nir;
	ByName<ExportedFunction> functions;
	/// Empty for a module without one.
	std::string name;
	std::vector<engine::details::ImportDeclaration> imports;
};

/// What the name of the adapter of an exported function adds to the name of the function.
inline constexpr const char* ADAPTER_SUFFIX = "$call";

/// The recorded module, which is written out and verified the first time.
std::shared_ptr<const SealedModule> seal(NautilusModuleRef module);

} // namespace nautilus::capi

struct NautilusOpaqueFunction {
	/// The place an operation is made at: a function, an arm of an `if` or a part of a loop. A value can be used while
	/// the scope it was made in is open.
	struct Scope {
		enum class Kind : uint8_t { Function, Then, Else, LoopCondition, LoopBody, LoopStep, ForHeader, ForBody };
		Kind kind;
		uint32_t serial;
	};
	struct Value {
		nautilus::tracing::ValueRef ref;
		NautilusType type;
		bool variable;
		uint32_t depth;
		uint32_t scopeSerial;
	};
	struct ForLoop {
		NautilusValue index, step;
	};

	NautilusModuleRef module;
	std::string name;
	/// Unique in the process: a value of another function is recognized by it.
	uint32_t serial;
	NautilusType result;
	std::vector<NautilusType> parameters;
	bool exported;
	nautilus::tracing::nirtrace::FunctionRecorder* recorder;

	std::vector<Value> values;
	std::vector<Scope> scopes;
	std::vector<ForLoop> forLoops;
	uint32_t nextScopeSerial = 0;

	/// The first error of a builder call; the function records nothing more after it.
	NautilusStatus status = NAUTILUS_OK;
	std::string message;
	bool finished = false;
};

struct NautilusOpaqueModule {
	struct Binding {
		uint32_t size, align;
	};
	std::string name;
	nautilus::capi::ByName<Binding> bindings;
	std::vector<nautilus::engine::details::ImportDeclaration> imports;
	std::unique_ptr<nautilus::tracing::nirtrace::ModuleRecorder> recorder =
	    std::make_unique<nautilus::tracing::nirtrace::ModuleRecorder>();
	std::deque<NautilusOpaqueFunction> functions;
	std::unordered_set<std::string> names;
	std::shared_ptr<const nautilus::capi::SealedModule> sealed;
	/// Set when sealing started, so that one that failed is not repeated on a spent recorder.
	bool closed = false;
};

struct NautilusOpaqueOptions {
	nautilus::engine::ModuleOptions options;
	nautilus::SymbolResolver resolver;
};

namespace nautilus::capi {

/// A failure the API reports with a specific status.
struct ApiError : std::exception {
	ApiError(NautilusStatus status, std::string message, std::string diagnostic = {})
	    : status(status), message(std::move(message)), diagnostic(std::move(diagnostic)) {
	}
	const char* what() const noexcept override {
		return message.c_str();
	}
	NautilusStatus status;
	std::string message;
	/// The code of the NIR diagnostic that it reports, "NIR-V005"; empty for other failures.
	std::string diagnostic;
};

void setError(NautilusStatus status, std::string message, std::string diagnostic = {}) noexcept;

/// The status and the message the last failure on this thread recorded.
NautilusStatus lastErrorStatus() noexcept;
const std::string& lastErrorMessage() noexcept;
const std::string& lastErrorDiagnostic() noexcept;

/// Fails with what the verifier has to say about @p module, if anything.
void requireValid(const nir::Module& module);

/// What @p error says, without the stack trace that some of Nautilus' own exceptions add.
inline std::string messageOf(const std::exception& error) {
	const auto* own = dynamic_cast<const RuntimeException*>(&error);
	return own != nullptr ? std::string(own->message()) : std::string(error.what());
}

inline void check(bool condition, NautilusStatus status, const char* message) {
	if (!condition) {
		throw ApiError(status, message);
	}
}

inline void require(bool condition, const char* message) {
	check(condition, NAUTILUS_ERROR_INVALID_ARGUMENT, message);
}

/// Runs @p body and turns any exception into the thread's last error, so that no C++ exception crosses the API.
/// Returns @p failure when one was thrown.
template <typename R, typename F>
R guarded(R failure, F&& body) noexcept {
	try {
		return body();
	} catch (const ApiError& e) {
		setError(e.status, e.message, e.diagnostic);
	} catch (const std::bad_alloc&) {
		setError(NAUTILUS_ERROR_OUT_OF_MEMORY, "out of memory");
	} catch (const std::exception& e) {
		setError(NAUTILUS_ERROR_INTERNAL, messageOf(e));
	} catch (...) {
		setError(NAUTILUS_ERROR_INTERNAL, "unknown error");
	}
	return failure;
}

/// `guarded` for a function that reports only a status.
template <typename F>
NautilusStatus status(F&& body) noexcept {
	const bool ok = guarded(false, [&] {
		body();
		return true;
	});
	return ok ? NautilusStatus {NAUTILUS_OK} : lastErrorStatus();
}

/// Reports what @p body throws, other than the API's own errors, with @p code.
template <typename F>
auto reportAs(NautilusStatus code, F&& body) {
	try {
		return body();
	} catch (const ApiError&) {
		throw;
	} catch (const std::bad_alloc&) {
		throw;
	} catch (const std::exception& e) {
		throw ApiError(code, messageOf(e));
	}
}

inline std::string_view view(NautilusStringRef str) {
	require(str.data != nullptr || str.length == 0, "string data is NULL");
	return str.length == 0 ? std::string_view {} : std::string_view {str.data, str.length};
}

/// Borrows @p str, which must outlive every use of the result.
inline NautilusStringRef borrow(const std::string& str) noexcept {
	return NautilusStringRef {str.c_str(), str.size()};
}

NautilusString own(const std::string& str);
NautilusBytes own(std::span<const uint8_t> bytes);

/// The callbacks of the caller as the engine calls them; empty for NULL.
SymbolNamer namerOf(NautilusSymbolNamer namer, void* user);
SymbolResolver resolverOf(NautilusSymbolResolver resolver, void* user);
/// The same with a @p user that lives as long as the last copy of the result.
SymbolResolver resolverOf(NautilusSymbolResolver resolver, std::shared_ptr<void> user);

/// Whether @p type is one of the core, which every function of the API takes.
inline bool isType(NautilusType type) noexcept {
	return type >= NAUTILUS_TYPE_VOID && type <= NAUTILUS_TYPE_PTR;
}
/// What the registry has about @p type if it is one of a plugin, else null.
const ext::TypeInfo* extensionInfo(NautilusType type) noexcept;
/// The type of the C++ API that a type of the core (`isType`) or of a plugin is.
Type internalType(NautilusType type) noexcept;
/// The type word that a type has in a signature.
nir::TypeWord typeWordOf(NautilusType type) noexcept;
/// The type of the API for a type word of a signature (13 §4.5.1). A 64-bit integer is
/// an I64: the word does not say whether it is signed.
NautilusType typeOf(nir::TypeWord word) noexcept;

/// The intrinsic or operation @p name of the extension registry: "name", or "name@version" to require a version that
/// serves the stated one.
uint32_t findIntrinsic(NautilusStringRef name);
uint16_t findOperation(NautilusStringRef name);
/// The name of several operations of a plugin (`ext::ComposedOpInfo`) that may throw or not, or null if it is none.
const ext::ComposedOpInfo* findComposed(NautilusStringRef name, bool mayThrow);
uint8_t findExtensionType(NautilusStringRef name);

/// The options of @p options, or none for NULL.
const engine::ModuleOptions& optionsOf(NautilusOptionsRef options) noexcept;

/// The name of a type of the core or of a plugin; "?" for a number that is no type.
const char* nameOf(NautilusType type) noexcept;

} // namespace nautilus::capi
