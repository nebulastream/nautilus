
#pragma once

#include "nautilus/config.hpp"
#include "nautilus/tracing/AliveVariableHash.hpp"
#include "nautilus/tracing/Types.hpp"
#include <cstdint>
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

/// A reference that is counted already, on its way into the holder that will give it back.
struct [[nodiscard]] CountedRef {
	ValueRef ref;
};

/// Owns one reference to a traced value, which is what makes the value alive for the tracer.
///
/// Every `val<T>` has one, also outside a trace, where it holds the reference 0 ("no value"). That one is not counted,
/// so there the holder does nothing: the compiler sees the constant and drops the holder together with its destructor.
/// There is no move: the source keeps its reference, since a moved-from `val<T>` is still a variable.
class ValueRefHolder {
public:
	explicit ValueRefHolder(ValueRef ref) noexcept : ref(ref) {
		acquire(ref);
	}
	ValueRefHolder(const ValueRefHolder& other) noexcept : ValueRefHolder(other.ref) {
	}
	ValueRefHolder& operator=(const ValueRefHolder& other) noexcept {
		// in this order, so that a self-assignment does not give back the last reference
		acquire(other.ref);
		release(ref);
		ref = other.ref;
		return *this;
	}
	~ValueRefHolder() {
		release(ref);
	}

	ValueRef ref;

protected:
	/// Takes over a reference that is counted already.
	ValueRefHolder(CountedRef counted) noexcept : ref(counted.ref) {
	}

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

/// The holder of a value whose type only the tracer knows: that of an extension type (`ext::ExtensionValue`).
class TypedValueRefHolder : public ValueRefHolder {
public:
	TypedValueRefHolder(TypedValueRef valueRef) noexcept : ValueRefHolder(valueRef.ref), type(valueRef.type) {
	}
	TypedValueRefHolder(CountedRef counted, Type type) noexcept : ValueRefHolder(counted), type(type) {
	}
	operator TypedValueRef() const noexcept {
		return {ref, type};
	}

	Type type;
};

/// The holder of a value of a type that C++ knows, the `state` of a `val<T>`: only the reference takes space.
///
/// The tracer can hand it a value of another type: a pass that follows the recording after a merge gets what was
/// recorded there, also if host state that no static_val tracks made C++ do something else.
template <Type StaticType>
class StaticValueRefHolder : public ValueRefHolder {
public:
	StaticValueRefHolder(TypedValueRef valueRef) noexcept : ValueRefHolder(valueRef.ref) {
	}
	StaticValueRefHolder(CountedRef counted) noexcept : ValueRefHolder(counted) {
	}
	operator TypedValueRef() const noexcept {
		return {ref, StaticType};
	}

	static constexpr Type type = StaticType;
};

} // namespace nautilus::tracing
