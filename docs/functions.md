# Runtime Function Calls

<!-- examples: given engine::Options& options, val<int32_t> x -->

## Overview

Nautilus functions operate on `val<T>` values and are traced for compilation. Sometimes you need to call external C++ functions from within traced code. Nautilus provides `invoke()` and related utilities for this purpose.

## The invoke() Function

Use `invoke()` to call native C++ functions from traced code:

```cpp
int32_t add(int32_t x, int32_t y) {
    return x + y;
}

val<int32_t> myFunction(val<int32_t> x, val<int32_t> y) {
    return invoke(add, x, y);
}
```

The `invoke()` function:

- Takes a function pointer and `val<T>` or literal arguments
- Records the call in the execution trace
- Returns `val<R>` wrapping the result
- At runtime, calls the native function directly

The arguments convert to the parameter types as in C++: a `val<int32_t>` passed for a `double` or an `int8_t` is cast, an element `p[i]` is loaded, and a literal becomes a constant of the parameter's type. The same holds for `function()`, `memberFunc()`, function pointer values and `NautilusFunction`. A `val<E>` of an enum also passes for a parameter of the enum's underlying type and the other way round.

```cpp
double half(double x) {
    return x / 2;
}

val<double> halves(val<int32_t> x) {
    return invoke(half, x) + invoke(half, 3);
}
```

A `std::function` can be passed only if it holds a function pointer; `invoke()` throws `std::invalid_argument` otherwise.

## Void Functions

Functions that return `void` can also be called with `invoke()`:

```cpp
void voidFunc(int32_t x, int32_t y) {
    // side effects...
}

val<int32_t> callVoid(val<int32_t> x, val<int32_t> y) {
    invoke(voidFunc, x, y);
    return x;
}
```

## Lambda Functions

Use `+[]` to convert stateless lambdas to function pointers, which can then be passed to `invoke()`:

```cpp
val<int32_t> lambdaCall(val<int32_t> x) {
    return invoke(+[](int32_t x) { return x * 2; }, x);
}
```

Calls can be nested:

```cpp
val<int32_t> nestedLambda(val<int32_t> x) {
    return invoke(+[](int32_t x) { return x * 2; },
                  invoke(+[](int32_t x) { return x + 2; }, x));
}
```

## The function() Wrapper

Use `function()` to create a reusable callable object for repeated invocations of the same function:

```cpp
int32_t add(int32_t x, int32_t y) { return x + y; }

val<int32_t> callSameFunction(val<int32_t> x) {
    auto func = function(add);
    x = func(x, x);
    x = func(x, x);
    return x;
}
```

## Member Function Calls

Call member functions on traced pointers using `memberFunc<>()`:

```cpp
class MyClass {
public:
    int32_t get() { return value; }
    void add(int32_t x) { value += x; }
    int32_t value = 42;
};

val<int32_t> callMember(val<MyClass*> obj) {
    memberFunc<&MyClass::add>()(obj, 1);
    auto& func = memberFunc<&MyClass::get>();
    return func(obj);
}
```

The arguments of the member function follow the object. A `const` member function also takes a `val<const MyClass*>`.

## NAUTILUS_INLINE Macro

Mark functions for inlining into JIT-compiled code:

```cpp
#include <nautilus/inline.hpp>

NAUTILUS_INLINE int32_t add(int32_t x, int32_t y) {
    return x + y;
}
```

When a function marked with `NAUTILUS_INLINE` is called via `invoke()`, the MLIR backend can inline the function body directly into the generated code instead of emitting a call. Enable this behavior with:

```cpp
options.setOption("mlir.inline_invoke_calls", true);
```

Functions that the marked function calls are inlined with it if they are marked too. The first module that calls a function puts it together with everything it calls; later modules of the process take the result, so the first compiles take a few milliseconds longer than the ones after them.

The body is taken before Clang vectorizes and unrolls its loops, so that this happens for the CPU the generated code runs on. The optimizer also knows the values of small constants the function reads and what the library functions it calls do: a `std::vector` whose size turns out to be constant can disappear.

Some functions stay calls although they are marked. The pass names them while your code is compiled:

- a function that uses a `thread_local` variable,
- a function with inline assembly (an empty compiler barrier is fine).

Inlined code has no checks of AddressSanitizer or ThreadSanitizer, like all generated code. Those of UndefinedBehaviorSanitizer stay in it.

Note: `NAUTILUS_INLINE` only works with Clang. On GCC, it is a no-op.

## Function Attributes

Control optimization hints by passing `FunctionAttributes` to `invoke()`:

<!-- example: given int (*myFunction)(int, int), val<int> arg1, val<int> arg2 -->

```cpp
#include <nautilus/common/FunctionAttributes.hpp>

// ModRefInfo::ModRef - function may read and modify memory (default)
// ModRefInfo::Ref    - function only reads, does not modify (pure read)
constexpr FunctionAttributes funcAttr{ModRefInfo::ModRef};
invoke(funcAttr, myFunction, arg1, arg2);
```

This helps the compiler optimize around function calls. A `Ref`-only function's result may be cached, while `ModRef` prevents such optimization.

### Declaring what a callee does

A callee that is not `noexcept` is assumed to throw, and every call is assumed to read and write any memory. State
more with `invoke<...>` (from `nautilus/effects.hpp`, included by `function.hpp`); `function<...>(fn)` takes the same
declarations:

<!-- example-context
int32_t hash(int32_t x);
int32_t lookup(int32_t key);
int32_t size(const int32_t* p);
void fill(int32_t* p, int32_t n);
extern val<int32_t*> p;
extern val<int32_t> n;
-->

```cpp
invoke<no_throw>(&hash, x);            // never throws: no exception handling at the call site
invoke<pure, no_throw>(&lookup, x);    // merged with an equal call, hoisted out of loops, dropped if unused
invoke<readonly, no_throw>(&size, p);  // merged while no write lies between the calls
invoke<arg_mem_only, no_throw>(&fill, p, n);  // touches only memory behind its pointer arguments
```

`pure` and `readonly` imply that the callee returns, but not that it cannot throw: a call is merged only when it
is declared `no_throw` too (a `noexcept` function type is as good), and hoisted or dropped only when `pure` and
`no_throw`. A `NautilusFunction` is declared with `fn.declare<pure, no_throw>()`; the declaration takes precedence
over what the conversion infers from its body.

A wrong declaration is undefined behavior. `engine.checkDeclarations=true` verifies it on every call (a `no_throw`
callee that throws, a `pure` or `readonly` callee whose result changes between two calls) on the backends that call
through the recorded capture thunk (`tbc`, `asmjit`); a violation calls the handler set with
`compiler::setDeclarationViolationHandler`, which terminates by default.

With `ir.exceptionStatistics=true` the compilation statistics report the exception handling of the call sites: `exceptions.callSites`,
`exceptions.mayUnwindCallSites`, `exceptions.cleanupCallSites`, `exceptions.captureThunks` (call sites a backend without
unwind tables makes through a thunk), `exceptions.mlirThunks`, `exceptions.share`, and with `exceptions.recorded.*`
what the trace recorded before the conversion dropped the unwind entries of callees that cannot throw.

## Functions in Loops

`invoke()` works naturally inside loops:

<!-- example-context
int32_t add(int32_t x, int32_t y);
-->

```cpp
val<int32_t> loopWithCall(val<int32_t> count, val<int32_t> x) {
    val<int32_t> sum = 0;
    for (val<int32_t> i = 0; i < count; i = i + 1) {
        sum = invoke(add, sum, x);
    }
    return sum;
}
```

## Function Pointers as Values

A `val<R (*)(Args...)>` holds a function pointer that is only known at run time: a parameter, a field of a struct, or one of several functions. Calling it records an indirect call. The arguments are `val<T>` values or literals and convert to the parameter types as in C++.

```cpp
struct Node {
    int32_t (*callback)(int32_t);
};

val<int32_t> notify(val<Node*> node, val<int32_t (*)(int32_t)> fallback, val<int32_t> x) {
    val<int32_t (*)(int32_t)> callback = node.get(&Node::callback);
    if (callback == nullptr) {
        callback = fallback;
    }
    return callback(x) + fallback(10);
}
```

The callee may throw (see [exception handling](exception_handling.md)). A pointer type with `noexcept`, `val<R (*)(Args...) noexcept>`, saves the handling of exceptions. A function pointer does not convert to `bool`; compare it with `nullptr`.

## NautilusFunction

While `invoke()` calls external C++ functions that operate on raw types, `NautilusFunction` wraps functions that operate on `val<T>` types. This means the wrapped function's body is itself traced and compiled — enabling cross-function optimization and separate compilation of reusable components.

### Header

```cpp
#include <nautilus/nautilus_function.hpp>
```

### Basic Usage

Declare a function that uses `val<T>` parameters, then wrap it with `NautilusFunction`:

```cpp
val<int> add(val<int> a, val<int> b) {
    return a + b;
}

static auto nautilusAdd = NautilusFunction{"add", add};
```

Call it like a regular function inside traced code:

<!-- example: continues -->

```cpp
val<int> myFunction(val<int> a, val<int> b) {
    return nautilusAdd(a, b);
}
```

### How It Differs from invoke()

| Feature | `invoke()` | `NautilusFunction` |
|---------|-----------|-------------------|
| Wrapped function signature | Raw types (`int`, `float`) | `val<T>` types |
| Function body | Opaque to the tracer | Traced and compiled |
| Cross-function optimization | Limited (call boundary) | Possible (body is visible) |
| Use case | Calling external/library code | Composing traced functions |

### Void Functions

`NautilusFunction` supports functions with no return value:

```cpp
void increment(val<int*> x) {
    *x = *x + val<int>(10);
}

static auto nautilusIncrement = NautilusFunction{"increment", increment};

val<int> use(val<int*> ptr) {
    nautilusIncrement(ptr);
    return *ptr;
}
```

### Lambda Functions

Wrap lambdas directly — CTAD deduces the template parameter:

```cpp
auto nautilusMul = NautilusFunction{
    "mul", [](val<int> x, val<int> y) -> val<int> { return x * y; }
};
```

### Member Functions

Bind a member function to an instance using `bind_instance<>()`:

```cpp
struct Calculator {
    val<int> sub(val<int> a, val<int> b) {
        return a - b;
    }
};

static Calculator calc;
auto nautilusSub = NautilusFunction{
    "sub", bind_instance<&Calculator::sub>(calc)
};
```

### Local NautilusFunctions

A `NautilusFunction` can be a local variable of the traced code. Two of them are different functions if their names, the
places where they are made or the values that they capture differ. Captured values are compared if the callable is plain
bytes (numbers and pointers, no padding, no `std::string`); otherwise give the functions different names:

```cpp
val<int64_t> addConstant(val<int64_t> x, std::string label, int64_t n) {
    NautilusFunction add {"add" + std::to_string(n), [label, n](val<int64_t> a) -> val<int64_t> { return a + n; }};
    return add(x);
}
```

### Nesting NautilusFunction Calls

`NautilusFunction` objects can call each other:

```cpp
val<int> inner(val<int> x) {
    return x * val<int>(2);
}

static auto nautilusInner = NautilusFunction{"inner", inner};

val<int> outer(val<int> x) {
    return nautilusInner(x) + val<int>(5);
}

static auto nautilusOuter = NautilusFunction{"outer", outer};

val<int> nested(val<int> a) {
    return nautilusOuter(a);  // calls inner through outer
}
```

### Obtaining a Compiled Function Pointer with getFuncPtr()

`getFuncPtr()` returns a `val<RawFuncPtr>` — a traced function pointer to the compiled version of the wrapped function. This is useful for passing compiled functions as callbacks to external code via `invoke()`:

<!-- example-context
static auto nautilusAdd = NautilusFunction{"add", [](val<int> a, val<int> b) { return a + b; }};
-->

```cpp
int32_t applyFn(int32_t (*fn)(int32_t, int32_t), int32_t a, int32_t b) {
    return fn(a, b);
}

val<int32_t> useFuncPtr(val<int32_t> a, val<int32_t> b) {
    auto fnPtr = nautilusAdd.getFuncPtr();
    return invoke(applyFn, fnPtr, a, b);
}
```

During tracing, `getFuncPtr()` emits a `FUNC_ADDR` operation that registers the function for compilation. Outside tracing, it returns a pointer that runs the function in the interpreter. That pointer is valid as long as the `NautilusFunction` is, and at most 64 functions of one C++ type (for example, those that wrap a function pointer of one signature) can have one at a time.

### Important Constraints

- **Non-copyable and non-movable.** `NautilusFunction` captures internal state at construction time. Copying would create inconsistent state. Declare instances as `static` or at a scope that outlives all callers.
- **Static declaration pattern.** The typical pattern is to declare `NautilusFunction` objects as `static` variables at file scope, ensuring a single instance with stable lifetime.
- **Inline usage.** `NautilusFunction` can also be constructed inline within a traced function. This is useful for one-off wrappers but the object must remain alive for the duration of the call.
