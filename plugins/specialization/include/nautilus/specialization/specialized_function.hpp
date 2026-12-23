#pragma once

#include "nautilus/specialization/specialized_module.hpp"
#include <functional>
#include <source_location>
#include <type_traits>
#include <utility>

namespace nautilus {

/// A function that specializes itself: a `SpecializedModule` with one function, which has the rules.
template <typename Signature>
class SpecializedFunction;

template <typename R, typename... Args>
class SpecializedFunction<R(Args...)> {
public:
	using ValResult = std::conditional_t<std::is_void_v<R>, void, val<R>>;
	using Function = std::function<ValResult(val<Args>...)>;

	SpecializedFunction(const engine::NautilusEngine& engine, Function function, SpecializationOptions options = {},
	                    std::source_location location = std::source_location::current())
	    : module_(engine, std::move(options), location),
	      function_(compiled(std::move(function), location).template getFunction<R(Args...)>("execute")) {
	}
	SpecializedFunction(const SpecializedFunction&) = delete;
	SpecializedFunction& operator=(const SpecializedFunction&) = delete;

	R operator()(Args... args) const {
		return function_(std::forward<Args>(args)...);
	}

	/// See the functions of `SpecializedModule`.
	void specialize() {
		module_.specialize();
	}
	bool waitForSpecialization(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const {
		return module_.waitForSpecialization(timeout);
	}
	size_t releaseReplacedVersions() {
		return module_.releaseReplacedVersions();
	}
	[[nodiscard]] SpecializationMode mode() const {
		return module_.mode();
	}
	[[nodiscard]] uint32_t specializations() const {
		return module_.specializations();
	}
	[[nodiscard]] uint64_t deoptimizations() const {
		return module_.deoptimizations();
	}
	[[nodiscard]] std::exception_ptr lastError() const {
		return module_.lastError();
	}
	[[nodiscard]] SpecializationStatus status() const {
		return module_.status();
	}
	[[nodiscard]] std::shared_ptr<const compiler::CompilationStatistics> getStatistics() const {
		return module_.getStatistics();
	}

private:
	SpecializedModule& compiled(Function function, std::source_location location) {
		module_.registerFunction("execute", std::move(function), location);
		module_.compile();
		return module_;
	}

	SpecializedModule module_;
	SpecializedModuleFunction<R(Args...)> function_;
};

namespace details {

template <typename F>
struct SpecializedSignature;
template <typename... Args>
struct SpecializedSignature<std::function<void(val<Args>...)>> {
	using type = void(Args...);
};
template <typename R, typename... Args>
struct SpecializedSignature<std::function<val<R>(val<Args>...)>> {
	using type = R(Args...);
};

} // namespace details

/// `auto f = makeSpecialized(engine, kernel);` for a function or a lambda over `val`s.
template <typename F>
auto makeSpecialized(const engine::NautilusEngine& engine, F&& function, SpecializationOptions options = {},
                     std::source_location location = std::source_location::current()) {
	using Function = decltype(std::function(std::forward<F>(function)));
	return SpecializedFunction<typename details::SpecializedSignature<Function>::type>(
	    engine, std::forward<F>(function), std::move(options), location);
}

} // namespace nautilus
