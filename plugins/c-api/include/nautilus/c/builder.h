/*
 * Nautilus C API: building functions with structured control flow.
 *
 * A module is a set of functions. A function is written by calling one builder function per operation, and control flow
 * is stated with constructs that open and close, the C form of If/While/For of nautilus/control_flow.hpp:
 *
 *     // int64_t sum_to(int64_t n) { int64_t sum = 0; for (int64_t i = 0; i < n; i++) sum += i; return sum; }
 *     NautilusType params[] = {NAUTILUS_TYPE_I64};
 *     NautilusFunctionRef f = nautilus_module_add_function(module, nautilus_string_ref("sum_to"), NAUTILUS_TYPE_I64,
 *                                                          params, 1, NAUTILUS_LINKAGE_EXPORTED);
 *     NautilusValue n = nautilus_build_param(f, 0);
 *     NautilusValue sum = nautilus_build_variable(f, nautilus_build_int(f, NAUTILUS_TYPE_I64, 0));
 *     NautilusValue i = nautilus_begin_for(f, nautilus_build_int(f, NAUTILUS_TYPE_I64, 0), n,
 *                                          nautilus_build_int(f, NAUTILUS_TYPE_I64, 1));
 *     nautilus_build_assign(f, sum, nautilus_build_binary(f, NAUTILUS_OP_ADD, sum, i));
 *     nautilus_end_for(f);
 *     nautilus_build_return(f, sum);
 *     nautilus_function_finish(f);
 *
 * Nothing is executed or traced: the operations are recorded once, in the order of the calls. There are no blocks and
 * no phis. State that changes across a branch or a loop lives in variables (nautilus_build_variable), and the
 * conversion to SSA is the one that traced C++ functions go through.
 *
 * Errors are sticky
 * -----------------
 * A builder call that fails records the thread's last error, returns an invalid value (or an error status), and marks
 * the function as failed. Later calls on a failed function do nothing and return invalid values, so a sequence of calls
 * needs one check: nautilus_function_finish() returns the first error. The message of that error is the last error of
 * the thread after nautilus_function_finish().
 *
 * Which values may be used where
 * ------------------------------
 * A value belongs to the construct it was made in and to those nested in it: a value made in the arm of an `if` or in
 * the body of a loop cannot be used after it. Carry it out through a variable that was made outside. A value made in
 * the condition part of a loop can be used in the loop's body and step.
 *
 * Types of plugins
 * ----------------
 * A value can have a type that a plugin registered, such as a vector or a 128-bit integer: nautilus_ir_extension_type()
 * of nautilus/c/ir.h finds the type by its name. Such values can be variables, the values of
 * nautilus_build_select(), and what loads and stores access, at an address with the alignment of the type
 * (nautilus_ir_type_size()). Everything else is done by the operations of the plugin (nautilus_build_extension()), and
 * by its intrinsics (nautilus_build_call_intrinsic()) where they may throw. The parameters and results of functions
 * have types of the core.
 */
#ifndef NAUTILUS_C_BUILDER_H
#define NAUTILUS_C_BUILDER_H

#include "nautilus/c/common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* -- Modules and functions ----------------------------------------------- */

/* Functions that are compiled together and may call each other. Owned by the caller. */
typedef struct NautilusOpaqueModule* NautilusModuleRef;

/* A function of a module; borrowed from the module. */
typedef struct NautilusOpaqueFunction* NautilusFunctionRef;

/* A value of a function under construction. Copy it freely; it is a name, not storage. The all-zero value is the
 * invalid value. */
typedef struct {
	uint32_t id;
	uint32_t function;
} NautilusValue;

typedef int32_t NautilusLinkage;
enum {
	/* Only other functions of the module call it. */
	NAUTILUS_LINKAGE_INTERNAL = 0,
	/* Callable through the executable. */
	NAUTILUS_LINKAGE_EXPORTED = 1,
};

NAUTILUS_C_API NautilusModuleRef nautilus_module_create(void);
NAUTILUS_C_API void nautilus_module_dispose(NautilusModuleRef module);

/* Declares a function and opens it for building. Functions of one module can be built in any order and interleaved, and
 * a function can be called before it is built. The name must be unique in the module and not contain NUL. Fails with
 * NAUTILUS_ERROR_INVALID_STATE once the module was compiled or printed. */
NAUTILUS_C_API NautilusFunctionRef nautilus_module_add_function(NautilusModuleRef module, NautilusStringRef name,
                                                                NautilusType result, const NautilusType* params,
                                                                size_t param_count, NautilusLinkage linkage);

/* Gives the module a name. The functions a named module exports can be called from modules that are compiled later by
 * the same engine (nautilus_build_call_imported()). An engine has at most one executable of a named module at a time.
 */
NAUTILUS_C_API NautilusStatus nautilus_module_set_name(NautilusModuleRef module, NautilusStringRef name);

/* Closes the function and returns the first error of its builder calls. Every construct must be closed, and every path
 * of a function with a result must return one; a void function returns implicitly at its end. A module with a failed
 * function cannot be compiled. */
NAUTILUS_C_API NautilusStatus nautilus_function_finish(NautilusFunctionRef function);

/* The recorded module as NIR text, for debugging. Every function must be finished; the module can no longer be extended
 * afterwards. The text also shows the `<name>$call` functions that nautilus_executable_call() goes through. */
NAUTILUS_C_API NautilusStatus nautilus_module_print(NautilusModuleRef module, NautilusString* out);

/* -- Values -------------------------------------------------------------- */

/* False for the value a failed call returned. */
static inline bool nautilus_value_is_valid(NautilusValue value) {
	return value.function != 0;
}

/* The type of a value; NAUTILUS_TYPE_VOID for a value that is not of this function, and after the function is
 * finished. */
NAUTILUS_C_API NautilusType nautilus_value_type(NautilusFunctionRef function, NautilusValue value);

NAUTILUS_C_API NautilusValue nautilus_build_param(NautilusFunctionRef function, uint32_t index);

/* An integer constant; the value is truncated to the width of the type. */
NAUTILUS_C_API NautilusValue nautilus_build_int(NautilusFunctionRef function, NautilusType type, int64_t value);
/* A constant of type F32 or F64. */
NAUTILUS_C_API NautilusValue nautilus_build_float(NautilusFunctionRef function, NautilusType type, double value);
NAUTILUS_C_API NautilusValue nautilus_build_bool(NautilusFunctionRef function, bool value);
/* A constant of a type of a plugin: a copy of `size` bytes, which is the size of the type. */
NAUTILUS_C_API NautilusValue nautilus_build_bytes(NautilusFunctionRef function, NautilusType type, const void* bytes,
                                                  size_t size);
/* The address of host memory, which must stay valid for as long as the compiled code runs. */
NAUTILUS_C_API NautilusValue nautilus_build_pointer(NautilusFunctionRef function, const void* address);
/* The address that the resolver of the engine finds for `name` when the module is compiled or loaded. */
NAUTILUS_C_API NautilusValue nautilus_build_symbol(NautilusFunctionRef function, NautilusStringRef name);
/* The address of a read-only copy of `size` bytes that belongs to the module, and is saved with it. `align` is a power
 * of two of at most 4096. */
NAUTILUS_C_API NautilusValue nautilus_build_data(NautilusFunctionRef function, const void* bytes, size_t size,
                                                 uint32_t align);
/* The address of the runtime binding `name`: memory that every compile and load of the module is given anew
 * (nautilus_options_set_binding()). All uses of a name in a module state the same size and alignment. */
NAUTILUS_C_API NautilusValue nautilus_build_binding(NautilusFunctionRef function, NautilusStringRef name, uint32_t size,
                                                    uint32_t align);

/* The address of a function of the same module, as a PTR: what nautilus_build_call_indirect() calls, or what a plugin
 * takes for a kernel. */
NAUTILUS_C_API NautilusValue nautilus_build_function_address(NautilusFunctionRef function, NautilusFunctionRef callee);

/* A variable that starts as a copy of `initial`. An operation that uses it reads the value it holds at that point. */
NAUTILUS_C_API NautilusValue nautilus_build_variable(NautilusFunctionRef function, NautilusValue initial);
/* Writes `value` to a variable. Only values of nautilus_build_variable() and the index of a `for` are variables. */
NAUTILUS_C_API NautilusStatus nautilus_build_assign(NautilusFunctionRef function, NautilusValue variable,
                                                    NautilusValue value);

/* -- Operations ---------------------------------------------------------- */

/* Both operands have the same type, which is the type of the result. */
typedef int32_t NautilusBinaryOp;
enum {
	/* Integers (wrapping) and floats. */
	NAUTILUS_OP_ADD = 0,
	NAUTILUS_OP_SUB = 1,
	NAUTILUS_OP_MUL = 2,
	/* Integer division by zero, and the signed MIN / -1, throw: NAUTILUS_ERROR_EXCEPTION of nautilus_executable_call().
	 * REM takes integers only. */
	NAUTILUS_OP_DIV = 3,
	NAUTILUS_OP_REM = 4,
	/* Integers (bitwise) and bool (logical; both operands are evaluated). */
	NAUTILUS_OP_AND = 5,
	NAUTILUS_OP_OR = 6,
	NAUTILUS_OP_XOR = 7,
	/* Integers; the shift amount is taken modulo the width. SHR is arithmetic for signed types. */
	NAUTILUS_OP_SHL = 8,
	NAUTILUS_OP_SHR = 9,
};
NAUTILUS_C_API NautilusValue nautilus_build_binary(NautilusFunctionRef function, NautilusBinaryOp op,
                                                   NautilusValue left, NautilusValue right);

/* Both operands have the same type; the result is a bool. Bools compare with EQ and NE only. */
typedef int32_t NautilusCompareOp;
enum {
	NAUTILUS_CMP_EQ = 0,
	NAUTILUS_CMP_NE = 1,
	NAUTILUS_CMP_LT = 2,
	NAUTILUS_CMP_LE = 3,
	NAUTILUS_CMP_GT = 4,
	NAUTILUS_CMP_GE = 5,
};
NAUTILUS_C_API NautilusValue nautilus_build_compare(NautilusFunctionRef function, NautilusCompareOp op,
                                                    NautilusValue left, NautilusValue right);

/* The negation of an integer (wrapping) or float. */
NAUTILUS_C_API NautilusValue nautilus_build_neg(NautilusFunctionRef function, NautilusValue value);
/* The logical negation of a bool, or the bitwise complement of an integer. */
NAUTILUS_C_API NautilusValue nautilus_build_not(NautilusFunctionRef function, NautilusValue value);
/* Converts between numeric types as C++ static_cast does; a float that an integer type cannot hold saturates. A pointer
 * converts to and from integers only; compare with nautilus_build_pointer(f, NULL) to test it. */
NAUTILUS_C_API NautilusValue nautilus_build_cast(NautilusFunctionRef function, NautilusValue value, NautilusType type);
/* `condition ? a : b` without a branch; both are evaluated. */
NAUTILUS_C_API NautilusValue nautilus_build_select(NautilusFunctionRef function, NautilusValue condition,
                                                   NautilusValue a, NautilusValue b);

/* -- Memory -------------------------------------------------------------- */

/* The pointer moved by `bytes`, an I64 or U64 value. */
NAUTILUS_C_API NautilusValue nautilus_build_offset(NautilusFunctionRef function, NautilusValue pointer,
                                                   NautilusValue bytes);
NAUTILUS_C_API NautilusValue nautilus_build_load(NautilusFunctionRef function, NautilusType type,
                                                 NautilusValue pointer);
NAUTILUS_C_API NautilusStatus nautilus_build_store(NautilusFunctionRef function, NautilusValue pointer,
                                                   NautilusValue value);
/* Memory of the function's frame: one slot per call of this function, also inside a loop. `align` is a power of two of
 * at most 16. */
NAUTILUS_C_API NautilusValue nautilus_build_alloca(NautilusFunctionRef function, uint32_t size, uint32_t align);

/* -- Calls --------------------------------------------------------------- */

/* Calls a function of the same module; the arguments have the types of its parameters. The result of a void function is
 * a valid value of type VOID that no operation accepts. */
NAUTILUS_C_API NautilusValue nautilus_build_call(NautilusFunctionRef function, NautilusFunctionRef callee,
                                                 const NautilusValue* args, size_t arg_count);

/* Calls a native function with the C calling convention. Its signature is `result` and the types of the arguments. It
 * must return normally: unwinding out of it (a C++ exception, a Rust panic, longjmp) is undefined behavior. It can
 * report an error with nautilus_raise(), see nautilus_build_check_raised(). */
NAUTILUS_C_API NautilusValue nautilus_build_call_native(NautilusFunctionRef function, NautilusFunctionPointer target,
                                                        NautilusType result, const NautilusValue* args,
                                                        size_t arg_count);
/* What the caller of a native function guarantees about it, as a set of bits. A function that does not keep a guarantee
 * is undefined behavior. */
typedef uint32_t NautilusGuarantees;
enum {
	NAUTILUS_GUARANTEE_NONE = 0,
	/* Neither reads nor writes memory, and always returns: equal calls may be merged, moved or dropped. */
	NAUTILUS_GUARANTEE_PURE = 1u << 0,
	/* Does not write memory, and always returns. */
	NAUTILUS_GUARANTEE_READ_ONLY = 1u << 1,
	/* Does not read memory. */
	NAUTILUS_GUARANTEE_WRITE_ONLY = 1u << 2,
	/* Accesses only memory reachable through its pointer arguments. */
	NAUTILUS_GUARANTEE_ARGUMENT_MEMORY_ONLY = 1u << 3,
};
/* As nautilus_build_call_native(). At most one of PURE, READ_ONLY and WRITE_ONLY can be given. A pure or read-only
 * function must not call nautilus_raise(). */
NAUTILUS_C_API NautilusValue nautilus_build_call_native_guaranteed(NautilusFunctionRef function,
                                                                   NautilusFunctionPointer target,
                                                                   NautilusGuarantees guarantees, NautilusType result,
                                                                   const NautilusValue* args, size_t arg_count);
/* The same for the function that the resolver of the engine finds for `name`. */
NAUTILUS_C_API NautilusValue nautilus_build_call_symbol(NautilusFunctionRef function, NautilusStringRef name,
                                                        NautilusType result, const NautilusValue* args,
                                                        size_t arg_count);

/* The same for the function at the address `target`, a PTR. */
NAUTILUS_C_API NautilusValue nautilus_build_call_indirect(NautilusFunctionRef function, NautilusValue target,
                                                          NautilusType result, const NautilusValue* args,
                                                          size_t arg_count);

/* Throws if a native function called nautilus_raise() on this thread since the last check: the function is left as by a
 * division by zero, and nautilus_executable_call() returns NAUTILUS_ERROR_EXCEPTION with the message. */
NAUTILUS_C_API NautilusStatus nautilus_build_check_raised(NautilusFunctionRef function);

/* Calls a native function that may throw C++ exceptions. Not every backend can unwind through the code it generates, so
 * the call goes through `capture_thunk`: the function `nautilus::compiler::captureThrowingCall<Result, Args...>` of
 * nautilus/common/ExceptionTransport.hpp for the signature of `target`, which the C++ side provides. */
NAUTILUS_C_API NautilusValue nautilus_build_call_native_throwing(NautilusFunctionRef function,
                                                                 NautilusFunctionPointer target,
                                                                 NautilusFunctionPointer capture_thunk,
                                                                 NautilusType result, const NautilusValue* args,
                                                                 size_t arg_count);
/* The same for a function and a thunk that the resolver of the engine finds by name. */
NAUTILUS_C_API NautilusValue nautilus_build_call_symbol_throwing(NautilusFunctionRef function, NautilusStringRef name,
                                                                 NautilusStringRef capture_thunk, NautilusType result,
                                                                 const NautilusValue* args, size_t arg_count);

/* Calls an exported function of another module, which must be compiled by the same engine before this one and is kept
 * alive by it. Its signature is `result` and the types of the arguments; a mismatch is NAUTILUS_ERROR_LINK_FAILED when
 * this module is compiled. */
typedef int32_t NautilusImportKind;
enum {
	/* The function may throw. The module it is in must be built through the C API. */
	NAUTILUS_IMPORT_MAY_THROW = 0,
	/* The function cannot throw, which the compile checks; the call is direct. */
	NAUTILUS_IMPORT_NO_THROW = 1,
};
NAUTILUS_C_API NautilusValue nautilus_build_call_imported(NautilusFunctionRef function, NautilusStringRef module,
                                                          NautilusStringRef name, NautilusImportKind kind,
                                                          NautilusType result, const NautilusValue* args,
                                                          size_t arg_count);

/* Calls an intrinsic that Nautilus or a plugin of the process registered, such as "core.memcpy" or "std.sqrt_f64": a
 * function that a backend may replace by better code. A name may state the version it was written for
 * ("core.memcpy@1"). The arguments must have the types of the intrinsic, which can be types of plugins. */
NAUTILUS_C_API NautilusValue nautilus_build_call_intrinsic(NautilusFunctionRef function, NautilusStringRef name,
                                                           const NautilusValue* args, size_t arg_count);

/* Whether nautilus_build_call_intrinsic() finds `name`: the plugin that registers it may not be part of this library.
 */
NAUTILUS_C_API bool nautilus_has_intrinsic(NautilusStringRef name);

/* An operation that a plugin of the process registered, such as "simd.add_f32x8". The operands must have the types of
 * the operation. `result` is the type of its result, or VOID. */
NAUTILUS_C_API NautilusValue nautilus_build_extension(NautilusFunctionRef function, NautilusStringRef name,
                                                      NautilusType result, const NautilusValue* operands,
                                                      size_t operand_count);

/* Whether nautilus_build_extension() finds `name`. */
NAUTILUS_C_API bool nautilus_has_extension(NautilusStringRef name);

/* -- Control flow -------------------------------------------------------- */

/* if (condition) { ... } else { ... }. The else part is optional. */
NAUTILUS_C_API NautilusStatus nautilus_begin_if(NautilusFunctionRef function, NautilusValue condition);
/* The same with the probability, from 0 to 1, that the condition holds. */
NAUTILUS_C_API NautilusStatus nautilus_begin_if_probability(NautilusFunctionRef function, NautilusValue condition,
                                                            double probability);
NAUTILUS_C_API NautilusStatus nautilus_begin_else(NautilusFunctionRef function);
NAUTILUS_C_API NautilusStatus nautilus_end_if(NautilusFunctionRef function);

/* A loop has a condition part, which runs before every iteration, a body, and an optional step part, which runs after
 * the body and on nautilus_build_continue():
 *
 *     nautilus_begin_loop(f);
 *         condition = ...;
 *     nautilus_loop_while(f, condition);     // ends the condition part: leaves the loop if false
 *         body ...
 *     nautilus_loop_step(f);                 // optional
 *         step ...
 *     nautilus_end_loop(f);
 */
NAUTILUS_C_API NautilusStatus nautilus_begin_loop(NautilusFunctionRef function);
NAUTILUS_C_API NautilusStatus nautilus_loop_while(NautilusFunctionRef function, NautilusValue condition);
/* The same with the probability, from 0 to 1, that the loop runs another iteration. */
NAUTILUS_C_API NautilusStatus nautilus_loop_while_probability(NautilusFunctionRef function, NautilusValue condition,
                                                              double probability);
NAUTILUS_C_API NautilusStatus nautilus_loop_step(NautilusFunctionRef function);
NAUTILUS_C_API NautilusStatus nautilus_end_loop(NautilusFunctionRef function);

/* for (index = begin; index < end; index += step) { ... }: returns the index, a variable of the type of the bounds (an
 * integer type; all three have the same). The index can be used until nautilus_end_for(). `end` and `step` are read
 * again in every iteration if they are variables. */
NAUTILUS_C_API NautilusValue nautilus_begin_for(NautilusFunctionRef function, NautilusValue begin, NautilusValue end,
                                                NautilusValue step);
NAUTILUS_C_API NautilusStatus nautilus_end_for(NautilusFunctionRef function);

/* Says `attributes` (nautilus/c/common.h) about the innermost open loop, a nautilus_begin_loop() or a
 * nautilus_begin_for(): anywhere between its begin and its end, and the last call counts. Fails with
 * NAUTILUS_ERROR_INVALID_STATE if no loop is open. */
NAUTILUS_C_API NautilusStatus nautilus_set_loop_attributes(NautilusFunctionRef function,
                                                           NautilusLoopAttributes attributes);

/* Leaves the innermost loop, or starts its next iteration; valid in the body of a loop. As after `return`, the
 * operations that follow in the same arm or body are unreachable: they are checked but not recorded. */
NAUTILUS_C_API NautilusStatus nautilus_build_break(NautilusFunctionRef function);
NAUTILUS_C_API NautilusStatus nautilus_build_continue(NautilusFunctionRef function);

/* Returns from the function, from any construct. The value has the result type of the function. */
NAUTILUS_C_API NautilusStatus nautilus_build_return(NautilusFunctionRef function, NautilusValue value);
NAUTILUS_C_API NautilusStatus nautilus_build_return_void(NautilusFunctionRef function);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_BUILDER_H */
