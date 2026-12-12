# Arithmetic Semantics

C++ leaves several arithmetic operations undefined: signed overflow, division by zero, `INT_MIN / -1`, shifts by
the bit width or more, and float-to-integer conversions of values that do not fit. A traced kernel runs on the
interpreter and is compiled by several backends (MLIR/LLVM, C++, bytecode, tiered bytecode, AsmJit), and each of them
would otherwise treat such an operation differently: a different result, a hardware trap, or an optimizer that
assumes the case never happens.

`val<T>` defines all of these operations, so a kernel computes the same result on the interpreter (with or without
tracing) and on every backend.

| Operation | Result |
|-----------|--------|
| Signed `+`, `-`, `*` overflow | Wraps around (two's complement), like unsigned arithmetic |
| `x / 0`, `x % 0` (integral) | Throws `nautilus::IntegerDivisionByZero` |
| `MIN / -1` (signed) | `MIN` (wraps around) |
| `MIN % -1` (signed) | `0` |
| `x << n`, `x >> n` | The shift amount is masked to the bit width of the result: `n & (bits - 1)` |
| Float to integer conversion | Truncates toward zero and saturates: values above the range give `MAX`, values below it give `MIN`, and NaN gives `0` |

Floating-point operations keep their IEEE semantics: `1.0 / 0.0` is infinity and `0.0 / 0.0` is NaN.

## Division by zero

`IntegerDivisionByZero` derives from `std::domain_error`. It is thrown where the division happens, both when the
kernel runs directly and in compiled code, and it unwinds through the compiled function like an exception thrown
by an `invoke`d function (see [exception_handling.md](exception_handling.md)):

```cpp
auto divide = engine.registerFunction(+[](val<int32_t> x, val<int32_t> y) { return x / y; });
try {
	divide(10, 0);
} catch (const nautilus::IntegerDivisionByZero&) {
	// handle the error
}
```

## Cost

The checks are part of the traced code, so the optimizer removes them where it can prove they are not needed:

- Dividing by a constant other than `0` and `-1` (`x / 7`), or shifting by a constant (`x << 3`), adds nothing:
  the constant is checked or masked when the kernel is traced.
- Dividing by a value adds a zero check and, for signed types, a select for `-1`.
- Shifting by a value adds an `and` with the bit mask. Most targets mask the amount in hardware, so the backend
  usually folds it away.
- Converting a float to an integer adds range comparisons and selects.

## Implementation

The checks are built from the ordinary traced operations in `val.hpp` (`details::div`, `details::mod`,
`details::shl`, `details::shr` and `details::saturatingFloatToInt`), so the IR and the backends only ever see
operations whose result is defined. Constant folding never folds an operation whose result C++ leaves undefined, and
loop-invariant code motion never hoists a division whose divisor might be zero.

The tests in `nautilus/test/execution-tests/DefinedSemanticsExecutionTest.cpp` check each case on the interpreter
and on every backend.
