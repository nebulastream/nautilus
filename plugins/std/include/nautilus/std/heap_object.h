#pragma once

#include "nautilus/function.hpp"
#include "nautilus/val_ptr.hpp"

namespace nautilus::detail {

template <class T>
void deleteObject(T* object) noexcept {
	delete object;
}

/// Lets the compiled code delete *object also when a later call throws or when an explicit exit (`Break()`,
/// `Return(v)`) leaves the scope of its owner: the delete that deleteHeapObject records is on the normal path only.
///
/// The tracer keeps the variable @p object, not its present value: what it holds when the call throws is deleted. So an
/// owner gives the object away by setting the variable to null, which also works in only one arm of a branch, and stays
/// registered until its destructor calls deleteHeapObject. That keeps the order of destruction that of C++.
template <class T>
void registerHeapObject([[maybe_unused]] const val<T*>& object) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		tracing::registerDestructor(object.getState(), reinterpret_cast<void*>(deleteObject<T>));
	}
#endif
}

template <class T>
void deleteHeapObject(const val<T*>& object) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		tracing::unregisterDestructor(object.getState());
	}
#endif
	invoke(deleteObject<T>, object);
}

/// The object on the heap that a val of a standard library type owns; null after it was moved or released.
template <class T>
class HeapObject {
protected:
	/// Takes ownership of @p object.
	explicit HeapObject(const val<T*>& object) : data_ptr(object) {
		registerHeapObject(data_ptr);
	}

	HeapObject(const HeapObject& other) : HeapObject(invoke(copyOf, other.data_ptr)) {
	}

	HeapObject(HeapObject&& other) : HeapObject(other.data_ptr) {
		other.data_ptr = nullptr;
	}

	HeapObject& operator=(const HeapObject& other) {
		if (this != &other) {
			data_ptr = invoke(assign, data_ptr, other.data_ptr);
		}
		return *this;
	}

	~HeapObject() {
		deleteHeapObject(data_ptr);
	}

	val<T*> data_ptr;

private:
	static T* copyOf(T* object) {
		return object == nullptr ? nullptr : new T(*object);
	}

	static T* assign(T* target, T* source) {
		if (target == nullptr || source == nullptr) {
			auto* copy = copyOf(source);
			delete target;
			return copy;
		}
		*target = *source;
		return target;
	}
};

} // namespace nautilus::detail
