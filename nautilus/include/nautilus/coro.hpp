#pragma once

#include "nautilus/Engine.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/compiler/CoroRuntime.hpp"
#include "nautilus/config.hpp"
#include "nautilus/function.hpp"
#include "nautilus/region.hpp"
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <source_location>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

#ifdef ENABLE_TRACING
#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#endif

#if defined(__clang__) || defined(__GNUC__)
#define NAUTILUS_CORO_NOINLINE __attribute__((noinline))
#else
#define NAUTILUS_CORO_NOINLINE
#endif

namespace nautilus {

namespace details {

template <typename T, typename = void>
struct coro_raw_type {
	using type = T;
};

template <typename T>
struct coro_raw_type<T, std::void_t<typename T::raw_type>> {
	using type = typename T::raw_type;
};

template <typename T>
using coro_raw_type_t = typename coro_raw_type<T>::type;

struct InterpretedCoroControl {
	CoroFrameHeader* header = nullptr;
	void* rootCoroAddr = nullptr;
	void* activeLeafAddr = nullptr;
};

inline InterpretedCoroControl*& currentInterpretedControl() noexcept {
	thread_local InterpretedCoroControl* ptr = nullptr;
	return ptr;
}

class ActiveInterpretedControlScope {
public:
	explicit ActiveInterpretedControlScope(InterpretedCoroControl* ctrl) noexcept : prev_(currentInterpretedControl()) {
		currentInterpretedControl() = ctrl;
	}
	~ActiveInterpretedControlScope() noexcept {
		currentInterpretedControl() = prev_;
	}
	ActiveInterpretedControlScope(const ActiveInterpretedControlScope&) = delete;
	ActiveInterpretedControlScope& operator=(const ActiveInterpretedControlScope&) = delete;

private:
	InterpretedCoroControl* prev_;
};

class coro_promise_base {
public:
	using RootCompleteHook = void (*)(void* rootFrame, coro_promise_base* self) noexcept;

	struct FinalAwaiter {
		bool await_ready() const noexcept {
			return false;
		}

		std::coroutine_handle<> await_suspend(std::coroutine_handle<>) noexcept {
			auto cont = promise.continuation_;
			auto hook = promise.onRootComplete_;
			void* rootFrame = promise.rootFrame_;
			if (hook != nullptr) {
				hook(rootFrame, &promise);
			}
			return cont;
		}

		void await_resume() const noexcept {
		}

		coro_promise_base& promise;
	};

	std::suspend_always initial_suspend() noexcept {
		return {};
	}

	FinalAwaiter final_suspend() noexcept {
		return FinalAwaiter {*this};
	}

	void unhandled_exception() {
		throw;
	}

	void setContinuation(std::coroutine_handle<> cont) noexcept {
		continuation_ = cont;
	}

	void bindRootCompletion(void* rootFrame, RootCompleteHook hook) noexcept {
		rootFrame_ = rootFrame;
		onRootComplete_ = hook;
	}

private:
	std::coroutine_handle<> continuation_ = std::noop_coroutine();
	RootCompleteHook onRootComplete_ = nullptr;
	void* rootFrame_ = nullptr;
};

template <typename T>
class coro_promise : public coro_promise_base {
public:
	coro<T> get_return_object() noexcept;

	template <typename U>
	    requires std::is_convertible_v<U, T>
	void return_value(U&& valObj) {
		resultSlot = std::forward<U>(valObj);
	}

	// Pre-constructed at promise creation so multi-path `co_return`s trace assignments
	// into one shared ValueRef instead of diverging LiveVariableHash across branches.
	T resultSlot {};
};

template <>
class coro_promise<void> : public coro_promise_base {
public:
	coro<void> get_return_object() noexcept;

	void return_void() noexcept {
	}
};

} // namespace details

/**
 * @brief Traced / dual-mode C++20 coroutine return type for Nautilus functions.
 *
 * Supports `coro<val<T>>`, `coro<void>`, sub-coroutine composition via `co_await`,
 * external async operations via `async_invoke`, and region-scoped sub-coroutines
 * via `coro_region`.
 */
template <typename T = void>
class [[nodiscard]] coro {
public:
	using value_type = T;
	using raw_type = details::coro_raw_type_t<T>;
	using promise_type = details::coro_promise<T>;
	using handle_type = std::coroutine_handle<promise_type>;

	coro() noexcept = default;
	explicit coro(handle_type h) noexcept : handle_(h) {
	}

	coro(coro&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {
	}

	coro& operator=(coro&& other) noexcept {
		if (this != &other) {
			if (handle_) {
				handle_.destroy();
			}
			handle_ = std::exchange(other.handle_, nullptr);
		}
		return *this;
	}

	coro(const coro&) = delete;
	coro& operator=(const coro&) = delete;

	~coro() {
		if (handle_) {
			handle_.destroy();
		}
	}

	bool await_ready() const noexcept {
		return !handle_ || handle_.done();
	}

	NAUTILUS_CORO_NOINLINE std::coroutine_handle<> await_suspend(std::coroutine_handle<> awaiting) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			// Drive the child coroutine inline on the current CPU stack so TagRecorder
			// sees this exact await_suspend frame on every traced operation inside it.
			handle_.resume();
			return awaiting;
		}
#endif
		handle_.promise().setContinuation(awaiting);
		return handle_;
	}

	T await_resume() {
		if constexpr (std::is_void_v<T>) {
			if (handle_) {
				auto h = std::exchange(handle_, nullptr);
				h.destroy();
			}
			return;
		} else {
			T result = std::move(handle_.promise().resultSlot);
			auto h = std::exchange(handle_, nullptr);
			h.destroy();
			return result;
		}
	}

	void resume() {
		if (handle_ && !handle_.done()) {
			handle_.resume();
		}
	}

	void resume_in_tracer() {
		resume();
	}

	[[nodiscard]] bool done() const noexcept {
		return !handle_ || handle_.done();
	}

	[[nodiscard]] handle_type release() noexcept {
		return std::exchange(handle_, nullptr);
	}

	[[nodiscard]] handle_type handle() const noexcept {
		return handle_;
	}

private:
	handle_type handle_ = nullptr;
};

namespace details {

template <typename T>
coro<T> coro_promise<T>::get_return_object() noexcept {
	return coro<T> {std::coroutine_handle<coro_promise<T>>::from_promise(*this)};
}

inline coro<void> coro_promise<void>::get_return_object() noexcept {
	return coro<void> {std::coroutine_handle<coro_promise<void>>::from_promise(*this)};
}

template <typename RawResult, bool NoUnwind, typename... RawArgs>
class AsyncInvokeAwaiter {
	using StartFn = std::conditional_t<
	    std::is_void_v<RawResult>,
	    std::conditional_t<NoUnwind, bool (*)(RawArgs..., void*) noexcept, bool (*)(RawArgs..., void*)>,
	    std::conditional_t<NoUnwind, bool (*)(RawArgs..., RawResult*, void*) noexcept,
	                       bool (*)(RawArgs..., RawResult*, void*)>>;

public:
	template <typename... CallArgs>
	explicit AsyncInvokeAwaiter(StartFn startFn, CallArgs&&... args)
	    : startFn_(startFn), capturedArgs_(val<RawArgs>(loadReference(std::forward<CallArgs>(args)))...) {
	}

	bool await_ready() const noexcept {
		return false;
	}

	bool await_suspend(std::coroutine_handle<> awaiting) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			compiler::ensureCoroIntrinsicsRegistered();
			FunctionAttributes framePtrAttrs;
			framePtrAttrs.noUnwind = true;
			framePtrAttrs.willReturn = true;
			framePtrAttrs.modRefInfo = ModRefInfo::NoModRef;

			FunctionAttributes suspendIfAttrs;
			suspendIfAttrs.noUnwind = true;
			suspendIfAttrs.willReturn = true;
			suspendIfAttrs.modRefInfo = ModRefInfo::ModRef;

			if constexpr (!std::is_void_v<RawResult>) {
				auto& slotRef = tracing::traceAlloca(sizeof(RawResult), alignof(RawResult));
				tracedSlot_.emplace(slotRef);
			}
			auto& framePtrRef =
			    tracing::traceCall(reinterpret_cast<void*>(&__nautilus_coro_frame_ptr), Type::ptr, {}, framePtrAttrs);
			val<void*> framePtr(framePtrRef);
			val<bool> suspended = invokeTraced(std::index_sequence_for<RawArgs...> {}, framePtr);
			tracing::traceCall(reinterpret_cast<void*>(&__nautilus_coro_suspend_if), Type::b, {suspended.state},
			                   suspendIfAttrs);
			return false;
		}
#endif
		if (auto* ctrl = currentInterpretedControl(); ctrl != nullptr) {
			void* prevLeaf = ctrl->activeLeafAddr;
			ctrl->activeLeafAddr = awaiting.address();
			bool suspended = invokeNative(std::index_sequence_for<RawArgs...> {}, static_cast<void*>(ctrl->header));
			if (!suspended) {
				ctrl->activeLeafAddr = prevLeaf;
			}
			return suspended;
		}
		return invokeNative(std::index_sequence_for<RawArgs...> {}, awaiting.address());
	}

	auto await_resume() {
		if constexpr (std::is_void_v<RawResult>) {
			return;
		} else {
#ifdef ENABLE_TRACING
			if (tracing::inTracer()) {
				val<RawResult> loaded = **tracedSlot_;
				tracedSlot_.reset();
				return loaded;
			}
#endif
			return val<RawResult>(nativeResult_);
		}
	}

private:
#ifdef ENABLE_TRACING
	template <size_t... Is>
	val<bool> invokeTraced(std::index_sequence<Is...>, const val<void*>& framePtr) {
		if constexpr (std::is_void_v<RawResult>) {
			return invoke(startFn_, std::get<Is>(capturedArgs_)..., framePtr);
		} else {
			return invoke(startFn_, std::get<Is>(capturedArgs_)..., *tracedSlot_, framePtr);
		}
	}
#endif

	template <size_t... Is>
	bool invokeNative(std::index_sequence<Is...>, void* coroHandleAddr) {
		if constexpr (std::is_void_v<RawResult>) {
			return startFn_(RawValueResolver<RawArgs>::getRawValue(std::get<Is>(capturedArgs_))..., coroHandleAddr);
		} else {
			return startFn_(RawValueResolver<RawArgs>::getRawValue(std::get<Is>(capturedArgs_))..., &nativeResult_,
			                coroHandleAddr);
		}
	}

	struct EmptySlot {};
	using NativeSlot = std::conditional_t<std::is_void_v<RawResult>, EmptySlot, RawResult>;
#ifdef ENABLE_TRACING
	using TracedSlot = std::conditional_t<std::is_void_v<RawResult>, EmptySlot, std::optional<val<RawResult*>>>;
#endif

	StartFn startFn_;
	std::tuple<val<RawArgs>...> capturedArgs_;
	[[no_unique_address]] NativeSlot nativeResult_ {};
#ifdef ENABLE_TRACING
	[[no_unique_address]] TracedSlot tracedSlot_ {};
#endif
};

template <typename F, typename... Args>
class CoroRegionAwaitable {
	using CoroType = std::invoke_result_t<F&, Args&...>;
	using RetVal = typename CoroType::value_type;

	struct TracedOrNativeAwaiter {
		F factory;
		std::tuple<Args...> args;
		SourceLocation location;
		std::optional<CoroType> nativeChild {};
		std::conditional_t<std::is_void_v<RetVal>, char, std::optional<RetVal>> tracedResult {};

		bool await_ready() const noexcept {
			return false;
		}

		NAUTILUS_CORO_NOINLINE std::coroutine_handle<> await_suspend(std::coroutine_handle<> awaiting) {
#ifdef ENABLE_TRACING
			if (tracing::inTracer()) {
				if constexpr (!std::is_void_v<RetVal>) {
					tracedResult.emplace();
				}
				nautilus::region(RegionAttributes {"coro_region", location}, [&]() {
					CoroType inner = std::apply(factory, args);
					inner.resume_in_tracer();
					if constexpr (!std::is_void_v<RetVal>) {
						*tracedResult = inner.await_resume();
					} else {
						inner.await_resume();
					}
				});
				return awaiting;
			}
#endif
			nativeChild.emplace(std::apply(factory, std::move(args)));
			auto h = nativeChild->handle();
			if (!h || h.done()) {
				return awaiting;
			}
			h.promise().setContinuation(awaiting);
			return h;
		}

		RetVal await_resume() {
#ifdef ENABLE_TRACING
			if (tracing::inTracer()) {
				if constexpr (std::is_void_v<RetVal>) {
					return;
				} else {
					RetVal out = std::move(*tracedResult);
					tracedResult.reset();
					return out;
				}
			}
#endif
			if constexpr (std::is_void_v<RetVal>) {
				nativeChild->await_resume();
				nativeChild.reset();
				return;
			} else {
				RetVal out = nativeChild->await_resume();
				nativeChild.reset();
				return out;
			}
		}
	};

public:
	template <typename FnArg, typename... CallArgs>
	explicit CoroRegionAwaitable(SourceLocation location, FnArg&& factory, CallArgs&&... args)
	    : location_(location), factory_(std::forward<FnArg>(factory)), args_(std::forward<CallArgs>(args)...) {
	}

	TracedOrNativeAwaiter operator co_await() && {
		return TracedOrNativeAwaiter {std::move(factory_), std::move(args_), location_};
	}

private:
	SourceLocation location_;
	F factory_;
	std::tuple<Args...> args_;
};

template <typename RawResult, bool NoUnwind, typename ParamTuple, typename IndexSeq>
struct AsyncAwaiterFromTuple;

template <typename RawResult, bool NoUnwind, typename ParamTuple, size_t... Is>
struct AsyncAwaiterFromTuple<RawResult, NoUnwind, ParamTuple, std::index_sequence<Is...>> {
	using type = AsyncInvokeAwaiter<RawResult, NoUnwind, std::tuple_element_t<Is, ParamTuple>...>;
};

template <typename RawResult, bool NoUnwind, typename... AllParams>
struct AsyncStartFnParamsTraits {
	using ParamTuple = std::tuple<AllParams...>;
	static constexpr size_t N = sizeof...(AllParams);
	static constexpr bool valid = []() constexpr {
		if constexpr (std::is_void_v<RawResult>) {
			if constexpr (N >= 1) {
				return std::is_same_v<std::tuple_element_t<N - 1, ParamTuple>, void*>;
			}
			return false;
		} else {
			if constexpr (N >= 2) {
				return std::is_same_v<std::tuple_element_t<N - 2, ParamTuple>, RawResult*> &&
				       std::is_same_v<std::tuple_element_t<N - 1, ParamTuple>, void*>;
			}
			return false;
		}
	}();
	static constexpr size_t NumUserArgs = valid ? (std::is_void_v<RawResult> ? (N - 1) : (N - 2)) : 0;
	using Awaiter =
	    typename AsyncAwaiterFromTuple<RawResult, NoUnwind, ParamTuple, std::make_index_sequence<NumUserArgs>>::type;
};

template <typename RawResult, typename FnPtr>
struct AsyncStartFnTraits {
	static constexpr bool valid = false;
};

template <typename RawResult, typename... AllParams>
struct AsyncStartFnTraits<RawResult, bool (*)(AllParams...) noexcept>
    : AsyncStartFnParamsTraits<RawResult, true, AllParams...> {};

template <typename RawResult, typename... AllParams>
struct AsyncStartFnTraits<RawResult, bool (*)(AllParams...)>
    : AsyncStartFnParamsTraits<RawResult, false, AllParams...> {};

} // namespace details

/**
 * @brief Suspendable external async call inside a `nautilus::coro<T>`.
 *
 * `startFn` has signature `bool(RawArgs..., RawResult*, void* coroHandle)` (or
 * `bool(RawArgs..., void* coroHandle)` when `RawResult` is `void`).
 * Returning `false` indicates synchronous completion (`*outSlot` is already populated);
 * returning `true` suspends the coroutine until the caller/scheduler writes `*outSlot`
 * and resumes `coroHandle`.
 */
template <typename RawResult = void, typename FnPtr, typename... ValueArgs>
    requires details::AsyncStartFnTraits<RawResult, std::decay_t<FnPtr>>::valid
auto async_invoke(FnPtr&& startFn, ValueArgs&&... args) {
	using Awaiter = typename details::AsyncStartFnTraits<RawResult, std::decay_t<FnPtr>>::Awaiter;
	return Awaiter(+startFn, std::forward<ValueArgs>(args)...);
}

/**
 * @brief Traces a sub-coroutine call inside an isolated `nautilus::region(...)` scope.
 *
 * Prevents $O(2^K)$ path explosion when chaining sequential branched sub-coroutines by
 * merging the sub-coroutine's internal control flow at the region exit before resuming
 * outer symbolic execution. Uses C++20 CTAD so variadic `Args...` and default
 * `std::source_location::current()` compose seamlessly.
 */
template <typename F, typename... Args>
class coro_region {
public:
	explicit coro_region(F&& factory, Args&&... args, std::source_location location = std::source_location::current())
	    : awaitable_(SourceLocation::from(location), std::forward<F>(factory), std::forward<Args>(args)...) {
	}

	auto operator co_await() && {
		return std::move(awaitable_).operator co_await();
	}

private:
	details::CoroRegionAwaitable<std::decay_t<F>, std::decay_t<Args>...> awaitable_;
};

template <typename F, typename... Args>
coro_region(F&&, Args&&...) -> coro_region<F, Args...>;

namespace engine {

namespace details {

template <typename Signature>
struct coro_raw_signature;

template <typename T, typename... ValArgs>
struct coro_raw_signature<coro<T>(ValArgs...)> {
	using type = nautilus::details::coro_raw_type_t<T>(typename ValArgs::raw_type...);
};

template <typename Signature>
using coro_raw_signature_t = typename coro_raw_signature<Signature>::type;

#ifdef ENABLE_TRACING
template <size_t... Indices, typename CoroRet, typename... FunctionArguments>
std::function<void()> createCoroutineWrapper(std::index_sequence<Indices...>,
                                             std::function<CoroRet(FunctionArguments...)> func) {
	return std::function([func = std::move(func)]() {
		CoroRet coroObj = func(details::createTraceableArgument<FunctionArguments, Indices>()...);
		coroObj.resume_in_tracer();
		if constexpr (std::is_void_v<typename CoroRet::value_type>) {
			coroObj.await_resume();
			tracing::traceReturnOperation(Type::v, tracing::TypedValueRef());
		} else {
			auto returnValue = coroObj.await_resume();
			auto type = tracing::TypeResolver<typename decltype(returnValue)::raw_type>::to_type();
			tracing::traceReturnOperation(type, returnValue.state);
		}
	});
}

template <typename CoroRet, typename... FunctionArguments>
std::function<void()> createCoroutineWrapper(std::function<CoroRet(FunctionArguments...)> func) {
	return createCoroutineWrapper(std::make_index_sequence<sizeof...(FunctionArguments)> {}, std::move(func));
}

template <size_t... Indices, typename CoroRet, typename... FunctionArguments>
std::function<void()> createCoroutineWrapper(std::index_sequence<Indices...>, CoroRet (*fnptr)(FunctionArguments...)) {
	return std::function([=]() {
		CoroRet coroObj = fnptr(details::createTraceableArgument<FunctionArguments, Indices>()...);
		coroObj.resume_in_tracer();
		if constexpr (std::is_void_v<typename CoroRet::value_type>) {
			coroObj.await_resume();
			tracing::traceReturnOperation(Type::v, tracing::TypedValueRef());
		} else {
			auto returnValue = coroObj.await_resume();
			auto type = tracing::TypeResolver<typename decltype(returnValue)::raw_type>::to_type();
			tracing::traceReturnOperation(type, returnValue.state);
		}
	});
}

template <typename CoroRet, typename... FunctionArguments>
std::function<void()> createCoroutineWrapper(CoroRet (*fnptr)(FunctionArguments...)) {
	return createCoroutineWrapper(std::make_index_sequence<sizeof...(FunctionArguments)> {}, fnptr);
}
#endif

template <typename R>
struct InterpretedFrameLayout {
	static constexpr size_t kResultBytes = []() constexpr -> size_t {
		if constexpr (std::is_void_v<R>) {
			return 0;
		} else {
			return (sizeof(R) + 7U) & ~size_t {7U};
		}
	}();
	static constexpr size_t kControlOffset = CoroFrameHeader::kResultOffset + kResultBytes;
	static constexpr size_t kTotalSize = kControlOffset + sizeof(nautilus::details::InterpretedCoroControl);

	static nautilus::details::InterpretedCoroControl* control(void* rawFrame) noexcept {
		return reinterpret_cast<nautilus::details::InterpretedCoroControl*>(static_cast<uint8_t*>(rawFrame) +
		                                                                    kControlOffset);
	}
};

} // namespace details

/**
 * @brief A stable, lightweight coroutine handle returned by `CompiledModule::getCoroutine()`.
 *
 * Unifies compiled IR state-machine coroutines (`coro.lowering = "ir"` across all backends),
 * compiled LLVM switched-resume coroutines (`coro.lowering = "llvm"` on MLIR), interpreted
 * coroutines (`engine.Compilation = false`), and multi-tier JIT swaps behind one zero-overhead
 * C++20 `std::coroutine_handle<>`-compatible frame ABI.
 */
template <typename R, typename... Args>
class ModuleCoroutine<R(Args...)> {
	using ValReturnType = std::conditional_t<std::is_void_v<R>, void, val<R>>;
	using CoroFuncType = std::function<coro<ValReturnType>(val<Args>...)>;
	using RampFn = void* (*) (void*, Args...);
	using StepFn = void (*)(void*);

	struct Impl {
		enum class Mode : uint8_t {
			IRStateMachine,
			LLVMSwitchABI,
			Interpreted,
		};

		Mode mode = Mode::Interpreted;
		std::shared_ptr<compiler::Executable> executable;
		compiler::CoroutineMetadata meta {};
		StepFn rawStepFn = nullptr;
		bool directRawStep = false;
		std::shared_ptr<compiler::Executable::Invocable<void, void*>> stepInvocable;
		RampFn rampFn = nullptr;
		CoroFuncType interpretedFunc;
	};

	struct Entry {
		const compiler::Executable* executable;
		std::unique_ptr<const Impl> impl;
	};

	struct Cache {
		std::atomic<const Impl*> current {nullptr};
		std::atomic<uint64_t> version {~0ULL};
		std::mutex mutex;
		std::vector<Entry> entries;
	};

	std::shared_ptr<details::ModuleState> state_;
	std::string name_;
	std::shared_ptr<Cache> cache_;

	static void interpretedRootComplete(void* rawFrame, nautilus::details::coro_promise_base* basePromise) noexcept {
		auto* header = static_cast<CoroFrameHeader*>(rawFrame);
		if constexpr (!std::is_void_v<R>) {
			auto* promise = static_cast<nautilus::details::coro_promise<ValReturnType>*>(basePromise);
			R rawVal = nautilus::details::RawValueResolver<R>::getRawValue(promise->resultSlot);
			std::memcpy(static_cast<uint8_t*>(rawFrame) + CoroFrameHeader::kResultOffset, &rawVal, sizeof(R));
		} else {
			(void) basePromise;
		}
		header->resumeFn = nullptr;
		header->state = CoroFrameHeader::kDoneState;
		auto* ctrl = details::InterpretedFrameLayout<R>::control(rawFrame);
		if (ctrl->rootCoroAddr != nullptr) {
			void* addr = std::exchange(ctrl->rootCoroAddr, nullptr);
			ctrl->activeLeafAddr = nullptr;
			std::coroutine_handle<>::from_address(addr).destroy();
		}
		if (header->onComplete != nullptr) {
			header->onComplete(header->userCtx, header);
		}
	}

	static void interpretedResumeThunk(void* rawFrame) {
		auto* ctrl = details::InterpretedFrameLayout<R>::control(rawFrame);
		nautilus::details::ActiveInterpretedControlScope scope(ctrl);
		void* leaf = ctrl->activeLeafAddr;
		ctrl->activeLeafAddr = ctrl->rootCoroAddr;
		try {
			std::coroutine_handle<>::from_address(leaf).resume();
		} catch (...) {
			auto* header = static_cast<CoroFrameHeader*>(rawFrame);
			header->resumeFn = nullptr;
			header->state = CoroFrameHeader::kDoneState;
			if (ctrl->rootCoroAddr != nullptr) {
				void* addr = std::exchange(ctrl->rootCoroAddr, nullptr);
				ctrl->activeLeafAddr = nullptr;
				std::coroutine_handle<>::from_address(addr).destroy();
			}
			throw;
		}
	}

	static void interpretedDestroyThunk(void* rawFrame) noexcept {
		if (rawFrame == nullptr) {
			return;
		}
		auto* header = static_cast<CoroFrameHeader*>(rawFrame);
		auto* ctrl = details::InterpretedFrameLayout<R>::control(rawFrame);
		if (ctrl->rootCoroAddr != nullptr) {
			void* addr = std::exchange(ctrl->rootCoroAddr, nullptr);
			ctrl->activeLeafAddr = nullptr;
			std::coroutine_handle<>::from_address(addr).destroy();
		}
		if ((header->flags & CoroFrameHeader::kFlagOwnedAlloc) != 0U) {
			__nautilus_coro_free(rawFrame);
		}
	}

	void resolve() const {
		std::unique_lock<std::mutex> resolveLock(cache_->mutex);
		if (cache_->version.load(std::memory_order_relaxed) == state_->version.load(std::memory_order_relaxed)) {
			return;
		}
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		const compiler::Executable* key = state_->executable.get();
		const Impl* reused = nullptr;
		for (const auto& entry : cache_->entries) {
			if (entry.executable == key) {
				reused = entry.impl.get();
				break;
			}
		}
		if (reused != nullptr) {
			cache_->current.store(reused, std::memory_order_release);
		} else {
			cache_->entries.push_back({key, makeImpl()});
			cache_->current.store(cache_->entries.back().impl.get(), std::memory_order_release);
		}
		cache_->version.store(state_->version.load(std::memory_order_relaxed), std::memory_order_release);
	}

	std::unique_ptr<const Impl> makeImpl() const {
		auto impl = std::make_unique<Impl>();
		if (state_->executable) {
			impl->executable = state_->executable;
			const auto* meta = impl->executable->getCoroutineMetadata(name_);
			if (meta == nullptr) {
				throw std::runtime_error("Coroutine metadata not found for '" + name_ + "'");
			}
			impl->meta = *meta;
			if (meta->lowering == compiler::CoroutineMetadata::Lowering::LLVMSwitchABI) {
				impl->mode = Impl::Mode::LLVMSwitchABI;
				impl->rampFn = reinterpret_cast<RampFn>(impl->executable->getInvocableFunctionPtr(name_));
			} else {
				impl->mode = Impl::Mode::IRStateMachine;
				impl->rawStepFn = reinterpret_cast<StepFn>(impl->executable->getInvocableFunctionPtr(name_));
				impl->directRawStep = impl->executable->hasInvocableFunctionPtr() &&
				                      impl->executable->getExceptionPropagationMode(name_) ==
				                          compiler::ExceptionPropagationMode::NativeUnwind;
				if (!impl->directRawStep) {
					impl->stepInvocable = std::make_shared<compiler::Executable::Invocable<void, void*>>(
					    impl->executable->template getInvocableMember<void, void*>(name_));
				}
			}
		} else {
			impl->mode = Impl::Mode::Interpreted;
			impl->meta.frameSize = details::InterpretedFrameLayout<R>::kTotalSize;
			impl->meta.resultOffset = CoroFrameHeader::kResultOffset;
			try {
				impl->interpretedFunc = std::any_cast<CoroFuncType>(state_->interpretedFunctions.at(name_));
			} catch (const std::bad_any_cast&) {
				throw std::runtime_error("ModuleCoroutine type mismatch for '" + name_ + "'");
			}
		}
		return impl;
	}

	const Impl& currentImpl() const {
		if (cache_->version.load(std::memory_order_acquire) != state_->version.load(std::memory_order_acquire)) {
			resolve();
		}
		return *cache_->current.load(std::memory_order_acquire);
	}

	template <size_t... Is>
	static void writeFrameArgs(uint8_t* frameBuf, const std::vector<size_t>& offsets, std::index_sequence<Is...>,
	                           Args... args) noexcept {
		(std::memcpy(frameBuf + offsets[Is], &args, sizeof(Args)), ...);
		(void) frameBuf;
		(void) offsets;
	}

	NAUTILUS_NO_SANITIZE_FUNCTION static void invokeStep(const Impl& impl, void* frameBuf) {
		auto* header = static_cast<CoroFrameHeader*>(frameBuf);
		if (header->resumeFn == nullptr) {
			return;
		}
		if ((header->flags & CoroFrameHeader::kFlagInterpreted) != 0U) {
			header->resumeFn(frameBuf);
			return;
		}
		if (impl.mode == Impl::Mode::IRStateMachine) {
			// Refresh resumeFn on tiered promotion (e.g. bc/asmjit -> mlir) so both
			// ModuleCoroutine::resume and std::coroutine_handle::resume jump into tier-1.
			header->resumeFn = impl.rawStepFn;
			if (impl.directRawStep) {
				impl.rawStepFn(frameBuf);
			} else {
				(*impl.stepInvocable)(frameBuf);
			}
			return;
		}
		header->resumeFn(frameBuf);
	}

	NAUTILUS_NO_SANITIZE_FUNCTION static void* invokeRamp(RampFn rampFn, void* preallocBuf, Args... args) {
		return rampFn(preallocBuf, args...);
	}

	NAUTILUS_NO_SANITIZE_FUNCTION static void invokeDestroyThunk(CoroFrameHeader::DestroyFn destroyFn, void* frameBuf) {
		destroyFn(frameBuf);
	}

	uint8_t* initImpl(uint8_t* preallocBuf, Args... args) const {
		const Impl& impl = currentImpl();
		if (impl.mode == Impl::Mode::LLVMSwitchABI) {
			return static_cast<uint8_t*>(invokeRamp(impl.rampFn, preallocBuf, args...));
		}

		const bool owned = (preallocBuf == nullptr);
		uint8_t* buf = owned ? static_cast<uint8_t*>(__nautilus_coro_alloc(impl.meta.frameSize)) : preallocBuf;
		std::memset(buf, 0, CoroFrameHeader::kHeaderSize);
		auto* header = reinterpret_cast<CoroFrameHeader*>(buf);

		if (impl.mode == Impl::Mode::IRStateMachine) {
			header->resumeFn = impl.rawStepFn;
			header->destroyFn = &__nautilus_coro_default_destroy;
			header->state = 0;
			header->flags = owned ? CoroFrameHeader::kFlagOwnedAlloc : 0U;
			writeFrameArgs(buf, impl.meta.argOffsets, std::index_sequence_for<Args...> {}, args...);
			return buf;
		}

		// Interpreted C++20 coroutine mode.
		coro<ValReturnType> task = impl.interpretedFunc(make_value(args)...);
		auto h = task.release();
		h.promise().bindRootCompletion(buf, &interpretedRootComplete);

		header->resumeFn = &interpretedResumeThunk;
		header->destroyFn = &interpretedDestroyThunk;
		header->state = 0;
		header->flags = CoroFrameHeader::kFlagInterpreted | (owned ? CoroFrameHeader::kFlagOwnedAlloc : 0U);

		auto* ctrl = details::InterpretedFrameLayout<R>::control(buf);
		ctrl->header = header;
		ctrl->rootCoroAddr = h.address();
		ctrl->activeLeafAddr = h.address();
		return buf;
	}

public:
	using OnCompleteFn = CoroFrameHeader::OnCompleteFn;

	ModuleCoroutine(std::shared_ptr<details::ModuleState> state, std::string name)
	    : state_(std::move(state)), name_(std::move(name)), cache_(std::make_shared<Cache>()) {
	}

	ModuleCoroutine(const ModuleCoroutine& other)
	    : state_(other.state_), name_(other.name_), cache_(std::make_shared<Cache>()) {
	}

	ModuleCoroutine(ModuleCoroutine&&) noexcept = default;
	ModuleCoroutine& operator=(const ModuleCoroutine& other) {
		if (this != &other) {
			state_ = other.state_;
			name_ = other.name_;
			cache_ = std::make_shared<Cache>();
		}
		return *this;
	}
	ModuleCoroutine& operator=(ModuleCoroutine&&) noexcept = default;

	/// Size in bytes required for a caller-preallocated coroutine frame (`alignas(8)`).
	[[nodiscard]] size_t frameSize() const {
		return currentImpl().meta.frameSize;
	}

	/// Initialize a caller-owned preallocated `frameBuf` (`>= frameSize()`, 8-byte aligned)
	/// at initial suspend without running the coroutine body yet.
	void init(uint8_t* frameBuf, Args... args) const {
		(void) initImpl(frameBuf, args...);
	}

	/// Heap-allocate and initialize a coroutine frame at initial suspend. Destroy with `destroy(frame)`.
	[[nodiscard]] uint8_t* init(Args... args) const {
		return initImpl(nullptr, args...);
	}

	/// Initialize `frameBuf`, attach optional completion callback, and run up to the first suspension
	/// or completion. Returns `true` if suspended, `false` if already completed synchronously.
	bool start(uint8_t* frameBuf, OnCompleteFn onComplete, void* userCtx, Args... args) const {
		uint8_t* buf = initImpl(frameBuf, args...);
		auto* header = reinterpret_cast<CoroFrameHeader*>(buf);
		header->onComplete = onComplete;
		header->userCtx = userCtx;
		resume(buf);
		return !done(buf);
	}

	/// Heap-allocate a coroutine frame, attach optional completion callback, and run up to the first
	/// suspension or completion. Always free via `destroy(frame)` when no longer needed.
	[[nodiscard]] uint8_t* start(OnCompleteFn onComplete, void* userCtx, Args... args) const {
		uint8_t* buf = initImpl(nullptr, args...);
		auto* header = reinterpret_cast<CoroFrameHeader*>(buf);
		header->onComplete = onComplete;
		header->userCtx = userCtx;
		resume(buf);
		return buf;
	}

	/// Resume a suspended coroutine frame.
	void resume(void* frameBuf) const {
		const Impl& impl = currentImpl();
		invokeStep(impl, frameBuf);
	}

	/// Returns true when the coroutine has run to `co_return` completion.
	[[nodiscard]] static bool done(const void* frameBuf) noexcept {
		return static_cast<const CoroFrameHeader*>(frameBuf)->resumeFn == nullptr;
	}

	/// Reads the coroutine's `co_return` value once `done(frameBuf)` is true.
	template <typename Ret = R>
	    requires(!std::is_void_v<Ret>)
	[[nodiscard]] static Ret result(const void* frameBuf) noexcept {
		Ret out;
		std::memcpy(&out, static_cast<const uint8_t*>(frameBuf) + CoroFrameHeader::kResultOffset, sizeof(Ret));
		return out;
	}

	/// Destroys the coroutine frame (frees heap storage if allocated by `init(args...)` / `start(cb, ctx, args...)`;
	/// no-op deallocation for caller-supplied preallocated slabs).
	static void destroy(void* frameBuf) noexcept {
		if (frameBuf == nullptr) {
			return;
		}
		auto* header = static_cast<CoroFrameHeader*>(frameBuf);
		if (header->destroyFn != nullptr) {
			invokeDestroyThunk(header->destroyFn, frameBuf);
		}
	}

	/// Wraps `frameBuf` as a standard C++20 `std::coroutine_handle<>` (`from_address`, `.done()`, `.resume()`,
	/// `.destroy()`).
	[[nodiscard]] static std::coroutine_handle<> handle(void* frameBuf) noexcept {
		return std::coroutine_handle<>::from_address(frameBuf);
	}

	/// Synchronous convenience driver: runs the coroutine (resuming until `done()`) and returns its result.
	R operator()(Args... args) const {
		constexpr size_t kInlineSlack = 1024;
		const size_t needed = frameSize();
		alignas(8) uint8_t inlineBuf[kInlineSlack];
		uint8_t* buf = (needed <= kInlineSlack) ? inlineBuf : static_cast<uint8_t*>(__nautilus_coro_alloc(needed));
		init(buf, args...);
		if (needed > kInlineSlack) {
			reinterpret_cast<CoroFrameHeader*>(buf)->flags |= CoroFrameHeader::kFlagOwnedAlloc;
		}
		while (!done(buf)) {
			resume(buf);
		}
		if constexpr (std::is_void_v<R>) {
			destroy(buf);
			return;
		} else {
			R out = result(buf);
			destroy(buf);
			return out;
		}
	}
};

/**
 * @brief Single-coroutine handle returned by `NautilusEngine::registerCoroutine()`.
 */
template <typename R, typename... Args>
class CompiledCoroutine<R(Args...)> {
public:
	using OnCompleteFn = CoroFrameHeader::OnCompleteFn;

	explicit CompiledCoroutine(CompiledModule module)
	    : module_(std::move(module)), coro_(module_.getCoroutine<R(Args...)>("execute")) {
	}

	CompiledCoroutine(const CompiledCoroutine&) = delete;
	CompiledCoroutine(CompiledCoroutine&&) noexcept = default;
	CompiledCoroutine& operator=(const CompiledCoroutine&) = delete;
	CompiledCoroutine& operator=(CompiledCoroutine&&) noexcept = default;

	[[nodiscard]] size_t frameSize() const {
		return coro_.frameSize();
	}

	void init(uint8_t* frameBuf, Args... args) const {
		coro_.init(frameBuf, args...);
	}

	[[nodiscard]] uint8_t* init(Args... args) const {
		return coro_.init(args...);
	}

	bool start(uint8_t* frameBuf, OnCompleteFn onComplete, void* userCtx, Args... args) const {
		return coro_.start(frameBuf, onComplete, userCtx, args...);
	}

	[[nodiscard]] uint8_t* start(OnCompleteFn onComplete, void* userCtx, Args... args) const {
		return coro_.start(onComplete, userCtx, args...);
	}

	void resume(void* frameBuf) const {
		coro_.resume(frameBuf);
	}

	[[nodiscard]] static bool done(const void* frameBuf) noexcept {
		return ModuleCoroutine<R(Args...)>::done(frameBuf);
	}

	template <typename Ret = R>
	    requires(!std::is_void_v<Ret>)
	[[nodiscard]] static Ret result(const void* frameBuf) noexcept {
		return ModuleCoroutine<R(Args...)>::result(frameBuf);
	}

	static void destroy(void* frameBuf) noexcept {
		ModuleCoroutine<R(Args...)>::destroy(frameBuf);
	}

	[[nodiscard]] static std::coroutine_handle<> handle(void* frameBuf) noexcept {
		return ModuleCoroutine<R(Args...)>::handle(frameBuf);
	}

	R operator()(Args... args) const {
		return coro_(args...);
	}

	const compiler::Executable* getExecutable() const {
		return module_.getExecutable();
	}

	std::shared_ptr<const compiler::CompilationStatistics> getStatistics() const {
		return module_.getStatistics();
	}

private:
	CompiledModule module_;
	ModuleCoroutine<R(Args...)> coro_;
};

template <typename Signature>
ModuleCoroutine<Signature> CompiledModule::getCoroutine(const std::string& name) {
	return ModuleCoroutine<Signature>(state_, name);
}

template <typename Signature, typename F>
    requires std::is_function_v<Signature>
void NautilusModule::registerCoroutine(const std::string& name, F&& func, std::source_location location) {
	std::function<Signature> stdFunc(std::forward<F>(func));
	registerCoroutine(name, std::move(stdFunc), location);
}

template <typename T, typename... FunctionArguments>
void NautilusModule::registerCoroutine(const std::string& name, std::function<coro<T>(val<FunctionArguments>...)> func,
                                       [[maybe_unused]] std::source_location location) {
	interpretedFunctions_[name] = func;
#ifdef ENABLE_TRACING
	if (compiled_) {
		auto wrapper = details::createCoroutineWrapper(std::move(func));
		functions_.emplace_back(name, std::move(wrapper),
		                        std::unordered_map<std::string, std::string> {{"coroutine", "true"}}, nullptr,
		                        SourceLocation::from(location));
	}
#endif
}

template <typename T, is_val... FunctionArguments>
void NautilusModule::registerCoroutine(const std::string& name, coro<T> (*fnptr)(val<FunctionArguments>...),
                                       [[maybe_unused]] std::source_location location) {
	std::function<coro<T>(val<FunctionArguments>...)> func = fnptr;
	interpretedFunctions_[name] = func;
#ifdef ENABLE_TRACING
	if (compiled_) {
		auto wrapper = details::createCoroutineWrapper(fnptr);
		functions_.emplace_back(name, std::move(wrapper),
		                        std::unordered_map<std::string, std::string> {{"coroutine", "true"}}, nullptr,
		                        SourceLocation::from(location));
	}
#endif
}

template <typename T, is_val... FunctionArguments>
auto NautilusEngine::registerCoroutine(coro<T> (*fnptr)(val<FunctionArguments>...),
                                       std::source_location location) const {
	using RawR = nautilus::details::coro_raw_type_t<T>;
	auto module = createModule();
	module.registerCoroutine("execute", fnptr, location);
	return CompiledCoroutine<RawR(FunctionArguments...)>(module.compile());
}

template <typename T, typename... FunctionArguments>
auto NautilusEngine::registerCoroutine(std::function<coro<T>(val<FunctionArguments>...)> func,
                                       std::source_location location) const {
	using RawR = nautilus::details::coro_raw_type_t<T>;
	auto module = createModule();
	module.registerCoroutine("execute", std::move(func), location);
	return CompiledCoroutine<RawR(FunctionArguments...)>(module.compile());
}

template <typename Signature, typename F>
    requires std::is_function_v<Signature>
auto NautilusEngine::registerCoroutine(F&& func, std::source_location location) const {
	using RawSig = details::coro_raw_signature_t<Signature>;
	auto module = createModule();
	module.registerCoroutine<Signature>("execute", std::forward<F>(func), location);
	return CompiledCoroutine<RawSig>(module.compile());
}

} // namespace engine

} // namespace nautilus

#undef NAUTILUS_CORO_NOINLINE
