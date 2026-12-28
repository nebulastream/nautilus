
#pragma once

#include "nautilus/config.hpp"
#include "nautilus/tracing/AliveVariableHash.hpp"
#include "nautilus/tracing/Types.hpp"
#include <utility>
namespace nautilus::tracing {

class TracingInterface;

using ValueRef = uint32_t;

namespace detail {
/// The active tracer of this thread, and the reference counts of its current scope when they can be updated without a
/// virtual call (null while the scope is paused or no tracer is active). They are inline and `constinit`, so an access
/// is a single `%fs`-relative load in an executable and never goes through an initialization wrapper.
inline constinit thread_local TracingInterface* activeTracer = nullptr;
inline constinit thread_local AliveVariableHash* aliveFast = nullptr;
/// Set while the active tracer's current scope runs a pass that is already finished (paused): the holders of `val<T>`
/// then neither count nor call the tracer (the minimal paused path, R3 in
/// docs/plans/nautilus-0.4/01-tracing-frontend.md).
inline constinit thread_local bool pausedFast = false;
/// Count a reference to a traced value, or give one back. Out of line, so that a `val<T>` costs the code that uses it
/// only a test of its own reference.
void acquireValRef(ValueRef ref) noexcept;
void releaseValRef(ValueRef ref) noexcept;
} // namespace detail

struct TypedValueRef {
	ValueRef ref;
	Type type;

	constexpr TypedValueRef(ValueRef ref, Type type) noexcept : ref(ref), type(type) {
	}
	/// No value: 0 is never the reference of a traced one.
	constexpr TypedValueRef() noexcept : ref(0), type(Type::v) {
	}

	bool operator==(const TypedValueRef& rhs) const {
		return ref == rhs.ref;
	}

	bool operator!=(const TypedValueRef& rhs) const {
		return !(rhs == *this);
	}

	bool operator<(const TypedValueRef& rhs) const {
		return ref < rhs.ref;
	}

	bool operator>(const TypedValueRef& rhs) const {
		return rhs < *this;
	}

	bool operator<=(const TypedValueRef& rhs) const {
		return !(rhs < *this);
	}

	bool operator>=(const TypedValueRef& rhs) const {
		return !(*this < rhs);
	}
};

/// Owns one reference to a traced value, which is what makes the value alive for the tracer.
///
/// Every `val<T>` has one, also outside a trace, where it holds the reference 0 ("no value"). That one is not counted,
/// so there the holder does nothing: the compiler sees the constant and drops the holder together with its destructor.
/// There is no move: the source keeps its reference, since a moved-from `val<T>` is still a variable.
class TypedValueRefHolder {
public:
	TypedValueRefHolder(TypedValueRef valueRef) noexcept : valueRef(valueRef) {
		acquire(valueRef.ref);
	}
	TypedValueRefHolder(const TypedValueRefHolder& other) noexcept : TypedValueRefHolder(other.valueRef) {
	}
	TypedValueRefHolder& operator=(const TypedValueRefHolder& other) noexcept {
		// in this order, so that a self-assignment does not give back the last reference
		acquire(other.valueRef.ref);
		release(valueRef.ref);
		valueRef = other.valueRef;
		return *this;
	}
	~TypedValueRefHolder() {
		release(valueRef.ref);
	}
	operator const TypedValueRef&() const noexcept {
		return valueRef;
	}
	TypedValueRef valueRef;

private:
	static void acquire([[maybe_unused]] ValueRef ref) noexcept {
#ifdef ENABLE_TRACING
		if (ref != 0) {
			detail::acquireValRef(ref);
		}
#endif
	}
	static void release([[maybe_unused]] ValueRef ref) noexcept {
#ifdef ENABLE_TRACING
		if (ref != 0) {
			detail::releaseValRef(ref);
		}
#endif
	}
};

} // namespace nautilus::tracing
