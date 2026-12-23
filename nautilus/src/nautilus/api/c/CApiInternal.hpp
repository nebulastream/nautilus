#pragma once

// Internals shared by the translation units of the C API (docs/c-api.md). Not installed.

#include "nautilus/c/builder.h"
#include "nautilus/c/common.h"
#include "nautilus/c/engine.h"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/tracing/nir/ModuleRecorder.hpp"
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <new>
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
};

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
};

namespace nautilus::capi {

/// A failure the API reports with a specific status.
struct ApiError : std::exception {
	ApiError(NautilusStatus status, std::string message) : status(status), message(std::move(message)) {
	}
	const char* what() const noexcept override {
		return message.c_str();
	}
	NautilusStatus status;
	std::string message;
};

void setError(NautilusStatus status, std::string message) noexcept;

/// The status and the message the last failure on this thread recorded.
NautilusStatus lastErrorStatus() noexcept;
const std::string& lastErrorMessage() noexcept;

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
		setError(e.status, e.message);
	} catch (const std::bad_alloc&) {
		setError(NAUTILUS_ERROR_OUT_OF_MEMORY, "out of memory");
	} catch (const std::exception& e) {
		setError(NAUTILUS_ERROR_INTERNAL, e.what());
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
		throw ApiError(code, e.what());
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

/// The options of @p options, or none for NULL.
const engine::ModuleOptions& optionsOf(NautilusOptionsRef options) noexcept;

const char* nameOf(NautilusType type) noexcept;

} // namespace nautilus::capi
