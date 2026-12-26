# Pointers and Memory

<!-- examples: given val<int32_t*> ptr, val<int32_t*> ptr1, val<int32_t*> ptr2, val<int32_t*> array, val<int32_t> i, val<int32_t> value -->

## Overview

Nautilus supports pointer operations through `val<T*>`. Pointers can be used for array access, dereferencing, and memory operations. The tracer captures all pointer-based reads and writes so that the compiled code correctly handles memory access patterns.

## Creating Pointer Values

Pointer values can be created from raw pointers or by taking the address of an existing variable.

```cpp
// From a raw pointer
int32_t* raw_ptr = new int32_t[10];
val<int32_t*> ptr = raw_ptr;

// From address-of
int32_t globalVar;
val<int32_t*> globalPtr = &globalVar;
// Inside traced code:
val<int32_t> value = *val<int32_t*>(&globalVar);
```

## Array Indexing

The `[]` operator provides pointer-based array access, just like raw C++ pointers.

```cpp
val<int32_t> load(val<int32_t*> array, val<int32_t> index) {
    val<int32_t> value = array[index];
    return value;
}
```

A more complete example using a mask array for conditional summation:

```cpp
val<int32_t> conditionalSum(val<int32_t> size, val<bool*> mask, val<int32_t*> array) {
    val<int32_t> sum = 0;
    for (val<int32_t> i = 0; i < size; i++) {
        if (mask[i]) {
            sum += array[i];
        }
    }
    return sum;
}
```

### What pointer arithmetic traces

An offset C++ already knows -- a raw integer, a `bool` or a `static_val` -- is scaled by the element size in C++, so
`ptr + 2` on an `int32_t*` traces a single `CONST 8` and the pointer `ADD`, `ptr + 0` traces only a copy of `ptr`, and
`ptr.get(&S::field)` traces the field offset as one constant. A traced offset (`val<T>`) is converted to `size_t` and
multiplied by the element size, except on byte pointers (`int8_t*`, `char*`, ...), where it is added as it is.
Neither operand is copied, and `ptr[i]` loads through the computed address directly:

```
array[index]   (int32_t* array, val<int32_t> index)
    CONST  $3  4    :ui64
    CAST   $4  $2   :ui64
    MUL    $5  $4 $3 :ui64
    ADD    $6  $1 $5 :ptr
    LOAD   $7  $6   :i32
```

Dereferencing a pointer (`*ptr`, `*(ptr + i)`) copies it once: the `val<T&>` it returns must keep pointing to the old
address if `ptr` is reassigned while the reference is alive. The folding can be turned off with `engine.foldStaticConstants`
(see [options.md](options.md)).

## Dereferencing

Use the `*` operator to read the value that a pointer points to.

```cpp
val<int32_t> value = *ptr;
```

## Writing Through Pointers

Assign to a dereferenced pointer to perform a store operation.

```cpp
void writeToPtr(val<int32_t*> x) {
    val<int32_t> val = *x;
    if (val > 10) {
        *x = 1;
        return;
    }
    *x = 42;
}
```

## Pointer Comparisons

Pointers support null checks, equality comparisons, and ordering comparisons.

```cpp
// Null checks
val<bool> isNull = (ptr == nullptr);
val<bool> isNotNull = (ptr != nullptr);

// Pointer equality
val<bool> equal = (ptr1 == ptr2);
val<bool> notEqual = (ptr1 != ptr2);

// Pointer ordering
val<bool> less = (ptr1 < ptr2);
val<bool> lessEq = (ptr1 <= ptr2);
val<bool> greater = (ptr1 > ptr2);
val<bool> greaterEq = (ptr1 >= ptr2);

// With a raw pointer, which becomes a constant of the trace
static int32_t sentinel;
val<bool> atSentinel = (ptr1 == &sentinel);
```

## Void Pointer Casting

Use `static_cast` to cast a `val<void*>` to a typed pointer before accessing the underlying data.

```cpp
val<int32_t> castVoidPtr(val<void*> data) {
    auto intPtr = static_cast<val<int32_t*>>(data);
    return intPtr[0];
}
```

## Pointers to Structs

`get` returns a reference to a field and `set` stores a value, converted as an assignment converts it in C++. Both take a
pointer to a member, also of a base class. There is no `val` of the struct behind a pointer, so `*ptr` and `ptr[i]` do
not exist for one: use `(ptr + i).get(...)`.

```cpp
struct Entry {
    int64_t key;
    int32_t count;
    Entry* next;
};

val<int64_t> countEntries(val<Entry*> entry) {
    val<int64_t> sum = 0;
    while (entry != nullptr) {
        sum += val<int32_t>(entry.get(&Entry::count));
        entry.set(&Entry::count, 0);
        entry = val<Entry*>(entry.get(&Entry::next));
    }
    return sum;
}
```

A `val<Derived*>` converts to a `val<Base*>`, and back with a `static_cast`. As in C++, the cast moves the address if the
base class does not lie at the start of the object, and a null pointer stays null.

## Pointer Assignment

Pointers can be reassigned. Copies of a pointer value before reassignment retain the original address.

```cpp
val<int32_t> ptrAssignment(val<int32_t*> ptr, val<int32_t*> ptr2) {
    auto tempPtr = ptr;
    ptr = ptr2;
    return val<int32_t>(*ptr) + val<int32_t>(*tempPtr);
}
```

## Elements

`array[i]`, `*ptr` and `ptr.get(&S::field)` return a `val<T&>`, a reference to an element in memory. It behaves like the
`T&` of C++ and takes every operator that `val<T>` has, on either side:

<!-- example: given val<int32_t*> array, val<bool*> mask, val<int32_t**> pointers, val<int32_t> i, val<int32_t> j, val<int32_t> value, val<int32_t> sum -->
```cpp
array[i] = array[j];           // copies the element
array[i] += value;             // and -=, *=, /=, %=, &=, |=, ^=, <<=, >>=
array[i]++;                    // one load, one store
sum = 3 * array[i] + ~array[j];
if (mask[i] && array[i] < 5) {
    sum = 0;
}
val<int32_t> x = pointers[i][j]; // an element of a pointer to pointers
```

Every use of the reference reads or writes memory. To read an element once, store it in a `val<T>`:
`val<int32_t> x = array[i];`, not `auto x = array[i];`. An element of another type is converted explicitly:
`val<int32_t> x = val<int32_t>(bytes[i]);`.
