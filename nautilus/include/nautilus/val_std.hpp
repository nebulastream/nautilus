
/**
 * @file val_std.hpp
 * @brief Nautilus val<T> specialization for C++ class (struct) types.
 *
 * This header provides a `val<T>` partial template specialization for any C++ class/struct type
 * that is not itself a pointer. It enables traceable, stack-allocated value semantics for
 * user-defined aggregate types inside Nautilus-compiled functions.
 *
 * ## How it works
 *
 * A `val<MyStruct>` stores its data via an internal `val<MyStruct*>` that points to
 * engine-managed memory:
 *   - **Tracing mode**: the allocation is recorded as an IR `AllocaOperation`, which the
 *     MLIR/LLVM backend lowers to an `alloca` (stack slot).
 *   - **Interpreted mode**: memory comes from the thread-local `AllocationContext` arena that
 *     the engine sets up before each function call; it is freed automatically when the
 *     arena is destroyed at the call boundary.
 *
 * Construction, destruction and copying are all forwarded through `invoke()` so that
 * the tracing engine can record them as proper IR runtime-call operations.
 *
 * ## Supported operations
 *
 * | Operation                  | Supported | Notes                                              |
 * |----------------------------|-----------|----------------------------------------------------|
 * | Default construction       | Yes       | Non-trivial ctor forwarded through `invoke()`      |
 * | Parameterised construction | Yes       | `val<T>(val<A>, val<B>, …)` — args unwrapped via `unwrap_val_t` |
 * | Copy construction          | Yes       | `memcpy` for trivially-copyable; otherwise `invoke`|
 * | Copy assignment            | Yes       | same as copy construction                          |
 * | Move construction          | Yes       | Transfers the underlying alloca; no new allocation |
 * | Move assignment            | Yes       | `memcpy` for trivially-copyable; otherwise see rule 6 |
 * | Destruction                | Yes       | Non-trivial dtor forwarded through `invoke()`      |
 * | Field read  (`get`)        | Yes       | Returns `val<F&>` for arithmetic/pointer fields    |
 * | Field write (`set`)        | Yes       | Accepts what converts to `F`: val, element or plain |
 * | Arithmetic / comparison operators | No | Access fields then operate on their `val<>`s      |
 * | Method calls               | Via `invoke()` | Wrap member functions with a free function    |
 *
 * ## Rules and constraints
 *
 * 1. **Class types only**: The constraint is `std::is_class_v<T> && !std::is_pointer_v<T>`.
 *    This covers `struct` and `class` types. It does *not* cover:
 *    - Fundamental types (int, float, …) → use `val_arith.hpp`
 *    - Pointer types                      → use `val_ptr.hpp`
 *    - Enum types                         → use `val_enum.hpp`
 *    - Union types are technically class types but their aliasing rules make them unsafe here.
 *
 * 2. **Construction**: `val<T>` supports default construction and parameterised construction
 *    via `val<T>(val<A> a, val<B> b, …)`. Each argument's raw type is deduced through
 *    `details::unwrap_val_t` and a concrete `construct_with<RawArgs…>` instantiation is
 *    forwarded to `invoke()`, so the constructor call is recorded in the IR trace.
 *    Plain (non-val) arguments are also accepted and traced as constants.
 *    There is no constructor that wraps an existing `T` value; to work with an externally
 *    owned object, pass a pointer: `val<T*>`.
 *
 * 3. **Field access via member pointers**: `get()`/`set()` accept a pointer-to-member (`F T::*`).
 *    The field offset is computed once using `field_offset()` (pointer arithmetic on a local
 *    buffer). This works correctly for:
 *    - Direct data members of arithmetic, enum or pointer types.
 *    Limitations:
 *    - Nested class fields are not yet supported (returning `val<NestedStruct>` from `get()`).
 *    - Members of a virtual base class require an explicit pointer cast first (`val<Base*>`).
 *    - Bitfield members cannot form a member pointer (C++ restriction).
 *
 * 4. **No arithmetic/comparison operators on `val<T>`**: The class-type specialization only
 *    provides structural access (get/set). Operate on the retrieved `val<Field>` values instead.
 *
 * 5. **Engine-managed lifetime**: In non-tracing mode, `AllocationContext::get()` must return a
 *    non-null pointer. This is guaranteed when the function is called through the engine
 *    (`Engine::Compile`/`CompiledFunction::operator()`). Constructing a `val<ClassType>`
 *    outside an engine call will trigger an assertion failure.
 *
 * 6. **Moved-from objects**: a move construction transfers the storage, so the source has none. It
 *    can be destroyed or assigned to; reading or writing its fields would access the object it was
 *    moved to. A move assignment of a type that is not trivially copyable destroys the target and
 *    transfers the storage too. It must not move an object from the body of a traced loop to one that
 *    outlives the iteration (`best = std::move(candidate)`): the next iteration constructs its object
 *    in the same stack slot. Copy it instead.
 *
 * 7. **No virtual dispatch inside traced code**: Virtual method calls are not tracked by the
 *    tracer. Use `invoke()` with a non-virtual free function or lambda instead.
 *
 * ## Usage example
 *
 * ```cpp
 * #include <nautilus/val_std.hpp>
 *
 * struct Point {
 *     int32_t x, y;
 *     Point() : x(0), y(0) {}
 *     Point(int32_t x, int32_t y) : x(x), y(y) {}
 * };
 *
 * // Default construction + field set/get:
 * val<int32_t> sumPoint() {
 *     val<Point> p;                                    // default-constructs Point()
 *     p.set(&Point::x, 3);                             // traces a constant store
 *     p.set(&Point::y, 4);
 *     return p.get(&Point::x) + p.get(&Point::y);      // traced loads + add
 * }
 *
 * // Parameterised construction from traced values:
 * val<int32_t> sumPointArgs(val<int32_t> px, val<int32_t> py) {
 *     val<Point> p(px, py);                            // calls Point(int32_t, int32_t) via invoke
 *     return p.get(&Point::x) + p.get(&Point::y);
 * }
 *
 * // Passing a pointer to an external struct:
 * val<int32_t> getX(val<Point*> ptr) {
 *     return ptr.get(&Point::x);   // get() is also available on val<T*>
 * }
 * ```
 */

#pragma once

#include "nautilus/function.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_memcpy.hpp"
#include "nautilus/val_queries.hpp"
#include <concepts>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>

namespace nautilus {

namespace details {

/// Strips val<T> wrappers to their inner raw type.
/// val<int32_t>  → int32_t
/// val<int32_t*> → int32_t*
/// int32_t       → int32_t  (passthrough for plain types)
template <typename T>
struct unwrap_val {
	using type = T;
};
template <typename T>
struct unwrap_val<val<T>> {
	using type = T;
};
template <typename T>
using unwrap_val_t = typename unwrap_val<std::remove_cvref_t<T>>::type;

/// The raw type of a constructor argument: of the element for a val<T&>, of the value for a static_val, and the decayed
/// type of a plain value (a string literal is a const char*).
template <typename T>
using constructor_argument_t = literal_raw_t<std::remove_cvref_t<unwrap_val_t<std::decay_t<T>>>>;

/// A constructor argument as a val, which is what a traced call takes: a plain value becomes a constant.
template <typename Argument>
decltype(auto) constructorArgument(Argument&& argument) {
	if constexpr (is_val_type<std::remove_cvref_t<Argument>>) {
		return loadReference(std::forward<Argument>(argument));
	} else {
		using Raw = constructor_argument_t<Argument>;
		return val<Raw>(static_cast<Raw>(argument));
	}
}

template <typename ValueType>
val<ValueType*> nautilus_alloca() {
	return val<ValueType*>(NewStorage {});
}
} // namespace details

/**
 * val<T> specialization for C++ class/struct types (non-pointer).
 *
 * See the file-level documentation above for the full usage guide and limitations.
 */
template <typename ValueType>
    requires(std::is_class_v<ValueType> && !std::is_pointer_v<ValueType>)
class val<ValueType> : public val_queries<val<ValueType>> {
public:
	[[nodiscard]] static constexpr Type getType() {
		return Type::ptr;
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const {
		return value_ptr.getState();
	}
#endif

private:
	// All data lives behind a traced pointer so that loads, stores and the
	// alloca itself appear as first-class operations in the IR.
	// Without an address of its own: moved_ then lies in the padding at its end. Construct it in place, from
	// details::NewStorage or a val: GCC copies the result of a function into such a member, and a copy is recorded.
	[[no_unique_address]] val<ValueType*> value_ptr;

	// True after a move transferred ownership of value_ptr to another object.
	// Suppresses the destructor's traced destruct() call and the heap free so
	// that the resource is released exactly once.
	bool moved_ = false;

	static void construct(ValueType* ptr) noexcept(std::is_nothrow_default_constructible_v<ValueType>) {
		new (ptr) ValueType();
	}

	static void destruct(ValueType* ptr) noexcept {
		ptr->~ValueType();
	}

	void register_destructor() {
#ifdef ENABLE_TRACING
		if constexpr (!std::is_trivially_destructible_v<ValueType>) {
			if (tracing::inTracer()) {
				tracing::registerDestructor(value_ptr.getState(), reinterpret_cast<void*>(destruct));
			}
		}
#endif
	}

	void unregister_destructor() {
#ifdef ENABLE_TRACING
		if constexpr (!std::is_trivially_destructible_v<ValueType>) {
			if (tracing::inTracer()) {
				tracing::unregisterDestructor(value_ptr.getState());
			}
		}
#endif
	}

	// Hands other's cleanup registration over to this object (see move assignment).
	void transfer_destructor([[maybe_unused]] const val<ValueType>& other) {
#ifdef ENABLE_TRACING
		if constexpr (!std::is_trivially_destructible_v<ValueType>) {
			if (tracing::inTracer() && !other.moved_) {
				tracing::transferDestructor(other.value_ptr.getState(), value_ptr.getState());
			}
		}
#endif
	}

	static void copy_construct(ValueType* dst,
	                           ValueType* src) noexcept(std::is_nothrow_copy_constructible_v<ValueType>) {
		new (dst) ValueType(*src);
	}

	static void copy_assign(ValueType* dst, ValueType* src) noexcept(std::is_nothrow_copy_assignable_v<ValueType>) {
		*dst = *src;
	}

	// Generic placement-new helper for parameterised constructors.
	// A concrete instantiation (e.g. construct_with<int32_t, float>) is a plain function
	// pointer that invoke() can trace as a regular runtime call.
	template <typename... RawArgs>
	static void construct_with(ValueType* ptr,
	                           RawArgs... args) noexcept(std::is_nothrow_constructible_v<ValueType, RawArgs...>) {
		new (ptr) ValueType(args...);
	}

	// Constructs the copy of other in the storage that was just allocated for this object.
	void copy_into_new_storage(const val<ValueType>& other) {
		if constexpr (std::is_trivially_copyable_v<ValueType>) {
			nautilus::memcpy(value_ptr, other.value_ptr, sizeof(ValueType));
		} else {
			invoke(copy_construct, value_ptr, other.value_ptr);
		}
		register_destructor();
	}

	// Releases the resources owned by value_ptr (traced destruct + heap free in
	// interpreter mode) unless this object has been moved-from. Used by both
	// the destructor and move assignment.
	void release_storage() {
		if (moved_) {
			return;
		}
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
		if (!tracing::inTracer() && value_ptr.value == nullptr) {
			return; // constructed in an operand of `&&` or `||` that was skipped
		}
#endif
		if constexpr (!std::is_trivially_destructible_v<ValueType>) {
			unregister_destructor();
			invoke(destruct, value_ptr);
		}
		// Pair the aligned operator new in nautilus_alloca's interpreter
		// fallback with an aligned operator delete; without the
		// std::align_val_t overload, ASan flags a new-delete-type-mismatch
		// for any over-aligned ValueType.
#ifdef ENABLE_TRACING
		if (!tracing::inTracer()) {
			::operator delete(value_ptr.value, std::align_val_t {alignof(ValueType)});
		}
#else
		::operator delete(value_ptr.value, std::align_val_t {alignof(ValueType)});
#endif
	}

public:
	// Default-constructs the object on the traced stack.
	// For trivially-default-constructible types the ctor call is elided.
	val() : value_ptr(details::NewStorage {}) {
		if constexpr (!std::is_trivially_default_constructible_v<ValueType>) {
			invoke(val<ValueType>::construct, value_ptr);
		}
		register_destructor();
	}

	// Copy-constructs from another val<ValueType>.
	// Trivially-copyable types use a traced memcpy; others use copy_construct via invoke().
	val(const val<ValueType>& other) : value_ptr(details::NewStorage {}) {
		copy_into_new_storage(other);
	}

	// Move-constructs from another val<ValueType>.
	// Transfers the underlying alloca/heap pointer; no new allocation, no copy of
	// the object. The pointer itself is copied: the source stays a variable that can
	// be assigned again (std::swap does), and move assignment records that on the
	// source's reference, which must not be the one of this object too.
	// The source is left in a moved-from state and its destructor becomes a no-op.
	//
	// The landing-pad cleanup registered for the source is re-keyed onto this
	// object, in place: registering it anew would reorder it after every other value
	// currently live, wrong when a throw during unwind must run destructors in
	// reverse construction order.
	val(val<ValueType>&& other) noexcept : value_ptr(other.value_ptr) {
#ifdef ENABLE_TRACING
		if (tracing::skipsOperand()) {
			return; // nothing moves in an operand of `&&` or `||` that is skipped
		}
#endif
		transfer_destructor(other);
		moved_ = other.moved_;
		other.moved_ = true;
	}

	// Constructs the object from one or more traced (val<T>) or plain arguments.
	// Each argument's raw type is deduced via unwrap_val_t, which produces the concrete
	// construct_with<RawArgs...> instantiation passed to invoke().
	// The same-type guard ensures the dedicated copy/move constructors above are
	// always selected for val<ValueType> arguments instead of this template.
	template <typename... ValArgs>
	    requires(sizeof...(ValArgs) > 0 &&
	             !(sizeof...(ValArgs) == 1 && (std::same_as<std::remove_cvref_t<ValArgs>, val<ValueType>> || ...)))
	val(ValArgs&&... args) : value_ptr(details::NewStorage {}) {
		FunctionAttributes attrs;
		attrs.noUnwind = std::is_nothrow_constructible_v<ValueType, details::constructor_argument_t<ValArgs>...>;
		invoke(attrs, construct_with<details::constructor_argument_t<ValArgs>...>, value_ptr,
		       details::constructorArgument(std::forward<ValArgs>(args))...);
		register_destructor();
	}

	// Copy-assigns from another val<ValueType>.
	// Trivially-copyable types use a traced memcpy; others use copy_assign via invoke().
	//
	// An object that was moved from has no storage any more: the pointer still leads to the one of the object it was
	// moved to. It gets a new storage, holding a copy.
	val<ValueType>& operator=(const val<ValueType>& other) {
		if (moved_) {
			if (std::addressof(other) != this) {
				value_ptr = details::nautilus_alloca<ValueType>();
				copy_into_new_storage(other);
				moved_ = false;
			}
			return *this;
		}
		if constexpr (std::is_trivially_copyable_v<ValueType>) {
			nautilus::memcpy(value_ptr, other.value_ptr, sizeof(ValueType));
		} else {
			invoke(copy_assign, value_ptr, other.value_ptr);
		}
		return *this;
	}

	// Move-assigns from another val<ValueType>.
	//
	// A trivially copyable type is copied into the storage of this object, as C++ does. Taking over the storage of a
	// source that lives in the body of a traced loop would be wrong: a stack slot belongs to the place that allocates
	// it, so the next iteration constructs its object in the storage this one would still use.
	//
	// Any other type releases this object's storage, then transfers ownership of other's storage. So does an object
	// that was moved from, which has no storage to copy into; std::swap ends up here twice.
	//
	// Unlike the move constructor, `value_ptr` keeps its own SSA identity here:
	// the assignment is a traced store into this object's existing pointer slot,
	// which keeps loop-carried val<T>s correct. The landing-pad cleanup that was
	// registered for other's storage is therefore still keyed on other's slot,
	// which other's (moved-from) destructor never unregisters. Re-key it onto
	// this object's slot, in place, so that this object's destructor removes it
	// and a later throw neither destructs the value a second time nor runs it
	// out of reverse construction order.
	val<ValueType>& operator=(val<ValueType>&& other) noexcept {
		if (std::addressof(other) == this) {
			return *this;
		}
#ifdef ENABLE_TRACING
		if (tracing::skipsOperand()) {
			return *this;
		}
#endif
		if constexpr (std::is_trivially_copyable_v<ValueType>) {
			if (!moved_) {
#ifdef ENABLE_TRACING
				// An algorithm like std::vector::erase moves all its elements from one call site, in a loop the tracer
				// does not see: the pair of objects tells the copies apart.
				static_val<uint64_t> objects =
				    (uint64_t {value_ptr.getState().ref} << 32) | uint64_t {other.value_ptr.getState().ref};
#endif
				return *this = std::as_const(other);
			}
		}
		release_storage();
		value_ptr = other.value_ptr;
		transfer_destructor(other);
		moved_ = other.moved_;
		other.moved_ = true;
		return *this;
	}

	/**
	 * Read a data member.
	 *
	 * @tparam F   Field type (must be arithmetic, enum or pointer — class-typed fields are not yet supported).
	 * @param  pm  Pointer-to-member (e.g. `&MyStruct::field`).
	 * @return     A `val<F&>` reference that can be converted to `val<F>` for a load
	 *             or used as an lvalue for a store.
	 *
	 * `pm` may designate an inherited member, except one of a virtual base class.
	 */
	template <typename F, typename T = ValueType>
	    requires std::is_class_v<T>
	auto get(F T::* pm) {
		return value_ptr.get(pm);
	}

	/// The field of a const object, a `val<const F&>`: it can be read, but not assigned to.
	template <typename F, typename T = ValueType>
	    requires std::is_class_v<T>
	auto get(F T::* pm) const {
		return value_ptr.get(static_cast<const F T::*>(pm));
	}

	/**
	 * Write a direct data member from a traced value.
	 *
	 * @param pm     Pointer-to-member.
	 * @param value  The traced value to store.
	 */
	template <typename F, typename T = ValueType>
	    requires std::is_class_v<T>
	void set(F T::* pm, const val<F>& value) {
		return value_ptr.set(pm, value);
	}

	/**
	 * Write a direct data member from a plain (compile-time constant) value.
	 *
	 * The constant is wrapped in a `val<F>` constant operation before being stored,
	 * allowing the optimizer to propagate it.
	 *
	 * @param pm     Pointer-to-member.
	 * @param value  The constant value to store.
	 */
	template <typename F, typename T = ValueType>
	    requires std::is_class_v<T>
	void set(F T::* pm, F value) {
		return value_ptr.set(pm, value);
	}

	/// Sets a field to a value of another type, or to an element or another field; see val<T*>::set.
	template <typename F, details::field_value<F> V, typename T = ValueType>
	    requires std::is_class_v<T>
	void set(F T::* pm, V&& value) {
		return value_ptr.set(pm, std::forward<V>(value));
	}

	/**
	 * Returns a val<ValueType*> pointing to the engine-managed storage of this object.
	 *
	 * This is the primary mechanism for passing a stack-allocated val<Struct> as an
	 * output parameter to an invoke'd runtime function. Because runtime functions
	 * cannot return val<T> directly, the idiomatic pattern is:
	 *
	 *   val<Result> result;
	 *   invoke(myRuntimeFunc, &result, arg1, arg2);   // fills result via pointer
	 *   return result.get(&Result::field);
	 *
	 * In tracing mode the returned val<ValueType*> carries the SSA reference of
	 * the alloca so that all subsequent loads and stores through the pointer are
	 * correctly recorded in the IR.
	 */
	val<ValueType*> operator&() {
		return value_ptr;
	}

	// Destroys the object. For trivially-destructible types the dtor call is elided.
	// A moved-from val<T> skips both the traced destruct and the heap free so the
	// resource is released exactly once.
	~val() {
		release_storage();
	}
};
} // namespace nautilus
