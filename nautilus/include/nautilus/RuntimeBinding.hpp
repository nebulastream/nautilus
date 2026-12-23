#pragma once

#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/val.hpp"
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

/**
 * @file RuntimeBinding.hpp
 * @brief Typed handles to module-local process state (docs/plans/nautilus-0.4/07-serialization.md §4).
 *
 * A `RuntimeBindings` registry gives each object the application owns (a hash table, a buffer, operator state) a stable
 * identity; `bind<T>` returns a copyable `RuntimeBinding<T>`. Inside a traced function `handle.get()` is a `val<T*>`
 * that the NIR records as `bind.addr`: the identity, never the address. The module gets the address from the
 * registry snapshot it was compiled or loaded with, so the same module can be saved, loaded in another process and
 * bound to that process's objects.
 *
 * @code
 * nautilus::RuntimeBindings bindings;
 * auto total = bindings.bind<int64_t>("operator/17/total", &totalStorage);
 * auto module = engine.createModule();
 * module.setRuntimeBindings(bindings);
 * module.registerFunction<val<int64_t>(val<int64_t>)>("add", [total](val<int64_t> delta) {
 *     *total.get() += delta;
 *     return *total.get();
 * });
 * @endcode
 */

namespace nautilus {

namespace runtime_binding {

template <typename T>
constexpr std::string_view typeName() {
#if defined(__clang__) || defined(__GNUC__)
	return __PRETTY_FUNCTION__;
#elif defined(_MSC_VER)
	return __FUNCSIG__;
#else
#error "Runtime bindings require deterministic compiler type names"
#endif
}

/// The type spelling of the schema: the compiler's name of the type with its size and alignment, so that a change of
/// layout is a change of schema.
template <typename T>
std::string typeSchema() {
	auto schema = std::string(typeName<T>());
	if constexpr (std::is_void_v<T>) {
		return schema + ":0:1";
	} else {
		return schema + ":" + std::to_string(sizeof(T)) + ":" + std::to_string(alignof(T));
	}
}

} // namespace runtime_binding

template <typename T>
class RuntimeBinding {
	static_assert(std::is_object_v<T> || std::is_void_v<T>);

public:
	/// An unbound handle: `isBound()` is false and `get()` throws `std::logic_error`.
	RuntimeBinding() = default;

	[[nodiscard]] bool isBound() const noexcept {
		return entry_ != nullptr;
	}

	/// The address of the object. While a function is traced this records the binding (and throws
	/// `std::invalid_argument` if the handle does not belong to the registry snapshot of the module); otherwise it is
	/// the plain pointer.
	[[nodiscard]] val<T*> get() const {
		if (!entry_) {
			throw std::logic_error("Runtime binding handle is unbound");
		}
#ifdef ENABLE_TRACING
		if SHOULD_TRACE () {
			auto ref = tracing::traceRuntimeBinding(*entry_);
			return val<T*>(static_cast<T*>(entry_->address), ref);
		}
#endif
		return val<T*>(static_cast<T*>(entry_->address));
	}

private:
	friend class RuntimeBindings;
	explicit RuntimeBinding(std::shared_ptr<const runtime_binding::Entry> entry) : entry_(std::move(entry)) {
	}
	std::shared_ptr<const runtime_binding::Entry> entry_;
};

template <typename T>
RuntimeBinding<T> RuntimeBindings::bind(std::string identity, T* address) {
	static_assert(std::is_object_v<T> || std::is_void_v<T>);
	size_t size = 0;
	size_t align = 1;
	if constexpr (!std::is_void_v<T>) {
		size = sizeof(T);
		align = alignof(T);
	}
	return RuntimeBinding<T>(add(std::move(identity), runtime_binding::typeSchema<T>(), size, align,
	                             const_cast<void*>(static_cast<const volatile void*>(address))));
}

} // namespace nautilus
