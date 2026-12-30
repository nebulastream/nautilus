/*
 * Nautilus C API: reading and writing NIR, the SSA-level intermediate representation of Nautilus, for tools and for
 * front ends that have basic blocks already. To write functions by hand, use nautilus/c/builder.h.
 *
 *     int64_t abs(int64_t a) { return a < 0 ? -a : a; }
 *
 *     NautilusIrModuleRef module = nautilus_ir_module_create();
 *     NautilusType params[] = {NAUTILUS_TYPE_I64};
 *     NautilusIrBuilderRef b = nautilus_ir_add_function(module, nautilus_string_ref("abs"), NAUTILUS_TYPE_I64, params,
 *                                                       1, NAUTILUS_LINKAGE_EXPORTED, NAUTILUS_IR_ATTR_NO_UNWIND);
 *     NautilusIrBlock negative = nautilus_ir_append_block(b, NULL, 0);
 *     NautilusIrBlock done = nautilus_ir_append_block(b, params, 1);
 *     NautilusIrValue a = nautilus_ir_block_param(b, nautilus_ir_entry_block(b), 0);
 *     NautilusIrValue zero = nautilus_ir_const_int(b, NAUTILUS_TYPE_I64, 0);
 *     NautilusIrValue isNegative = nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_LT, a, zero);
 *     nautilus_ir_build_cond_br(b, isNegative, negative, NULL, 0, done, &a, 1);
 *     nautilus_ir_position_at_end(b, negative);
 *     NautilusIrValue operands[] = {zero, a};
 *     NautilusIrValue negated = nautilus_ir_build_op(b, NAUTILUS_IR_OP_SUB, 0, operands, 2);
 *     nautilus_ir_build_br(b, done, &negated, 1);
 *     nautilus_ir_position_at_end(b, done);
 *     nautilus_ir_build_ret(b, nautilus_ir_block_param(b, done, 0));
 *     if (nautilus_ir_module_finish(module) != NAUTILUS_OK) { ... nautilus_last_error_message() ... }
 *
 * Life of a module. A module is built, by one thread, until nautilus_ir_module_finish() writes it out and verifies it.
 * Modules that are parsed, loaded or lowered are finished from the start. A finished module can be read, compiled and
 * saved, from any number of threads; nautilus_ir_optimize() and nautilus_ir_canonicalize() replace what it contains and
 * must not run at the same time as anything else on it.
 *
 * Handles. Functions, blocks, values and callees are small structs that hold an id and the revision of the module it
 * belongs to. Finishing, optimizing and canonicalizing a module renumber it, which starts a new revision. A handle of
 * an earlier revision, of another module or, while building, of another function is rejected with
 * NAUTILUS_ERROR_STALE_HANDLE. An all-zero handle means "none".
 *
 * Errors while building are sticky, as in nautilus/c/builder.h: the first one is what nautilus_ir_module_finish()
 * returns. The rules of NIR itself (types of operands, dominance, ...) are checked by the verifier when the module is
 * finished. Its diagnostics are in the message, and nautilus_last_error_diagnostic() has the code of the first one.
 *
 * Types. A NIR value does not know whether it is signed; the operations that need to know have a flag. Where a function
 * of this header returns the type of a value, it is the signed one, and where it takes one, both are the same.
 * Signatures do tell I8, I16 and I32 from their unsigned counterparts, because the calling conventions do.
 *
 * Types of plugins (nautilus_ir_extension_type()) can be used for the parameters of blocks and functions, loads,
 * stores, SELECT, constants and calls; everything else is done by the operations of the plugin. Every backend compiles
 * them; one without a lowering for an operation calls the function that the plugin registered it with. An exported or a
 * native function can have such a type in its signature only if the plugin names a C type for it, and
 * nautilus_executable_call() cannot call such an exported function: pass the values in memory instead.
 */
#ifndef NAUTILUS_C_IR_H
#define NAUTILUS_C_IR_H

#include "nautilus/c/builder.h"
#include "nautilus/c/common.h"
#include "nautilus/c/engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* -- Handles ------------------------------------------------------------- */

typedef struct NautilusOpaqueIrModule* NautilusIrModuleRef;
/* Builds one function. Owned by its module; it can be left unfinished only by disposing of the module. */
typedef struct NautilusOpaqueIrBuilder* NautilusIrBuilderRef;

typedef struct {
	uint32_t id;
	uint32_t revision;
} NautilusIrFunction;
typedef struct {
	uint32_t id;
	uint32_t revision;
} NautilusIrBlock;
/* An instruction, which is the value it computes, or a constant. */
typedef struct {
	uint32_t id;
	uint32_t revision;
} NautilusIrValue;
/* What a call names: a function of the module, a native function, a function of another module or an intrinsic, with
 * its signature and attributes. */
typedef struct {
	uint32_t id;
	uint32_t revision;
} NautilusIrCallee;

/* -- Enumerations -------------------------------------------------------- */

/* The operations, with the numbers they have in images. */
typedef int32_t NautilusIrOp;
enum {
	/* An operation that this version of the header does not know. */
	NAUTILUS_IR_OP_UNKNOWN = -1,
	/* Not an operation: the value is a constant. */
	NAUTILUS_IR_OP_CONSTANT = 0,
	NAUTILUS_IR_OP_ADD = 1,
	NAUTILUS_IR_OP_SUB = 2,
	NAUTILUS_IR_OP_MUL = 3,
	NAUTILUS_IR_OP_DIV = 4,
	NAUTILUS_IR_OP_REM = 5,
	NAUTILUS_IR_OP_FNEG = 6,
	NAUTILUS_IR_OP_AND = 8,
	NAUTILUS_IR_OP_OR = 9,
	NAUTILUS_IR_OP_NOT = 10,
	NAUTILUS_IR_OP_BAND = 12,
	NAUTILUS_IR_OP_BOR = 13,
	NAUTILUS_IR_OP_BXOR = 14,
	NAUTILUS_IR_OP_BNOT = 15,
	NAUTILUS_IR_OP_SHL = 16,
	NAUTILUS_IR_OP_SHR = 17,
	NAUTILUS_IR_OP_CMP = 20,
	NAUTILUS_IR_OP_SELECT = 21,
	NAUTILUS_IR_OP_CAST = 24,
	NAUTILUS_IR_OP_LOAD = 28,
	NAUTILUS_IR_OP_STORE = 29,
	NAUTILUS_IR_OP_ALLOCA = 30,
	NAUTILUS_IR_OP_CALL = 32,
	NAUTILUS_IR_OP_CALL_INDIRECT = 33,
	NAUTILUS_IR_OP_FUNCADDR = 34,
	NAUTILUS_IR_OP_BIND_ADDR = 36,
	NAUTILUS_IR_OP_DATA_ADDR = 37,
	NAUTILUS_IR_OP_PTR_CONST = 38,
	/* A parameter of a block; the parameters of the entry block are those of the function. */
	NAUTILUS_IR_OP_BLOCKARG = 40,
	NAUTILUS_IR_OP_BR = 48,
	NAUTILUS_IR_OP_CONDBR = 49,
	NAUTILUS_IR_OP_RET = 50,
	NAUTILUS_IR_OP_RESUME = 51,
	/* An operation of a plugin; nautilus_ir_symbol_name() has its name. */
	NAUTILUS_IR_OP_EXTENSION = 256,
};

/* Flag of DIV, REM and SHR: the operands are unsigned. */
#define NAUTILUS_IR_FLAG_UNSIGNED 1u
/* Flag of DIV and REM, set by nautilus_ir_build_checked_div(): throws instead of being undefined. */
#define NAUTILUS_IR_FLAG_CHECKED 2u

/* The flags of CMP. The unsigned predicates are for integers only; pointers always compare as unsigned. */
typedef int32_t NautilusIrPredicate;
enum {
	NAUTILUS_IR_CMP_EQ = 0,
	NAUTILUS_IR_CMP_NE = 1,
	NAUTILUS_IR_CMP_LT = 2,
	NAUTILUS_IR_CMP_LE = 3,
	NAUTILUS_IR_CMP_GT = 4,
	NAUTILUS_IR_CMP_GE = 5,
	NAUTILUS_IR_CMP_ULT = 8 + 2,
	NAUTILUS_IR_CMP_ULE = 8 + 3,
	NAUTILUS_IR_CMP_UGT = 8 + 4,
	NAUTILUS_IR_CMP_UGE = 8 + 5,
};

/* The flags of CAST. */
typedef int32_t NautilusIrCastKind;
enum {
	NAUTILUS_IR_CAST_SEXT = 0,
	NAUTILUS_IR_CAST_ZEXT = 1,
	NAUTILUS_IR_CAST_TRUNC = 2,
	NAUTILUS_IR_CAST_SITOFP = 3,
	NAUTILUS_IR_CAST_UITOFP = 4,
	NAUTILUS_IR_CAST_FPTOSI = 5,
	NAUTILUS_IR_CAST_FPTOUI = 6,
	NAUTILUS_IR_CAST_FPEXT = 7,
	NAUTILUS_IR_CAST_FPTRUNC = 8,
	NAUTILUS_IR_CAST_BITCAST = 9,
	NAUTILUS_IR_CAST_PTRTOINT = 10,
	NAUTILUS_IR_CAST_INTTOPTR = 11,
};

/* Guarantees about a function. A wrong one is undefined behavior; 0 promises nothing. */
typedef uint32_t NautilusIrAttributes;
enum {
	NAUTILUS_IR_ATTR_NO_ARG_READ = 1 << 0,    /* does not read memory that its arguments point to */
	NAUTILUS_IR_ATTR_NO_ARG_WRITE = 1 << 1,   /* does not write it */
	NAUTILUS_IR_ATTR_NO_OTHER_READ = 1 << 2,  /* does not read other memory */
	NAUTILUS_IR_ATTR_NO_OTHER_WRITE = 1 << 3, /* does not write other memory */
	NAUTILUS_IR_ATTR_NO_UNWIND = 1 << 4,      /* does not throw */
	NAUTILUS_IR_ATTR_WILL_RETURN = 1 << 5,    /* returns or throws eventually */
};

typedef int32_t NautilusIrCalleeKind;
enum {
	NAUTILUS_IR_CALLEE_INTERNAL = 0, /* a function of the module */
	NAUTILUS_IR_CALLEE_NATIVE = 1,
	NAUTILUS_IR_CALLEE_IMPORTED = 2,
	NAUTILUS_IR_CALLEE_INTRINSIC = 3,
};

/* -- Types ---------------------------------------------------------------- */

/* The type of a plugin with the given name, "plugin.type" or "plugin.type@version", or VOID and the error
 * NAUTILUS_ERROR_NOT_FOUND. */
NAUTILUS_C_API NautilusType nautilus_ir_extension_type(NautilusStringRef name);
/* The name of any type: "i64", or that of a plugin without the version. Empty for a number that is no type. */
NAUTILUS_C_API NautilusStringRef nautilus_ir_type_name(NautilusType type);
/* The size of a value in memory, and its alignment (may be NULL). 0 for VOID and for a number that is no type. */
NAUTILUS_C_API size_t nautilus_ir_type_size(NautilusType type, uint32_t* align);

/* -- Modules ------------------------------------------------------------- */

NAUTILUS_C_API NautilusIrModuleRef nautilus_ir_module_create(void);
NAUTILUS_C_API void nautilus_ir_module_dispose(NautilusIrModuleRef module);
/* The name that other modules import functions by. */
NAUTILUS_C_API NautilusStatus nautilus_ir_module_set_name(NautilusIrModuleRef module, NautilusStringRef name);

/* Writes the module out and verifies it. Blocks that control flow does not get to are dropped. */
NAUTILUS_C_API NautilusStatus nautilus_ir_module_finish(NautilusIrModuleRef module);

/* The text form of a module, which nautilus_ir_parse() reads. A module that did not verify can be printed too. */
NAUTILUS_C_API NautilusStatus nautilus_ir_print(NautilusIrModuleRef module, NautilusString* out);
NAUTILUS_C_API NautilusIrModuleRef nautilus_ir_parse(NautilusStringRef text);

/* The SSA form of a module of nautilus/c/builder.h, which is written out by this call. */
NAUTILUS_C_API NautilusIrModuleRef nautilus_ir_from_module(NautilusModuleRef module);

/* Runs the optional passes that `options` enable (ir.inline, ir.enableLICM, ir.enableStrengthReduction), or all of them
 * if it is NULL. Starts a new revision of the module. */
NAUTILUS_C_API NautilusStatus nautilus_ir_optimize(NautilusIrModuleRef module, NautilusOptionsRef options);
/* Brings the module into the canonical form, which is the same for modules that differ only in the order of their
 * parts. Starts a new revision of the module. */
NAUTILUS_C_API NautilusStatus nautilus_ir_canonicalize(NautilusIrModuleRef module);
/* A hash of the canonical form without the name of the module, and of the `options` (may be NULL) that change the
 * generated code: 32 hexadecimal digits. */
NAUTILUS_C_API NautilusStatus nautilus_ir_hash(NautilusIrModuleRef module, NautilusOptionsRef options,
                                               NautilusString* out);

/* Writes the module as an image (nautilus/c/image.h) without compiling it, and leaves it as it is. A module with
 * imports cannot be saved this way, because an image contains them: compile it and use nautilus_executable_save().
 * `namer` (may be NULL) names the addresses that have no name yet, in the image only. */
NAUTILUS_C_API NautilusStatus nautilus_ir_save(NautilusIrModuleRef module, NautilusSymbolNamer namer, void* user,
                                               NautilusBytes* out);
/* Reads an image. Whether its names and bindings can be found is checked when the module is compiled. */
NAUTILUS_C_API NautilusIrModuleRef nautilus_ir_load(const void* image, size_t size);

/* Compiles a finished module, as nautilus_engine_compile() does. Exported functions are called with
 * nautilus_executable_call(), which takes an I64 and a U64 for each 64-bit integer and returns an I64. */
NAUTILUS_C_API NautilusExecutableRef nautilus_ir_compile(NautilusEngineRef engine, NautilusIrModuleRef module,
                                                         NautilusOptionsRef overrides);

/* -- Building: functions and callees ------------------------------------- */

/* Adds a function and its entry block, whose parameters are those of the function, and positions the builder there. */
NAUTILUS_C_API NautilusIrBuilderRef nautilus_ir_add_function(NautilusIrModuleRef module, NautilusStringRef name,
                                                             NautilusType result, const NautilusType* params,
                                                             size_t param_count, NautilusLinkage linkage,
                                                             NautilusIrAttributes attributes);

/* Native code or data: by its address, or by a name that the resolver of the engine finds. */
typedef struct {
	const void* address;
	NautilusStringRef name; /* read if `address` is NULL */
} NautilusIrSymbol;

static inline NautilusIrSymbol nautilus_ir_address(const void* address) {
	NautilusIrSymbol symbol = {address, {0, 0}};
	return symbol;
}
static inline NautilusIrSymbol nautilus_ir_symbol(NautilusStringRef name) {
	NautilusIrSymbol symbol = {0, name};
	return symbol;
}

/* A function of this module, which may still be under construction. */
NAUTILUS_C_API NautilusIrCallee nautilus_ir_callee_internal(NautilusIrModuleRef module, NautilusIrBuilderRef function);
/* A native function. One without NAUTILUS_IR_ATTR_NO_UNWIND needs a `capture_thunk` (may be NULL otherwise), see
 * nautilus_build_call_native_throwing(). A `target` of NULL makes a callee for nautilus_ir_build_call_indirect(). */
NAUTILUS_C_API NautilusIrCallee nautilus_ir_callee_native(NautilusIrModuleRef module, const NautilusIrSymbol* target,
                                                          const NautilusIrSymbol* capture_thunk, NautilusType result,
                                                          const NautilusType* params, size_t param_count,
                                                          NautilusIrAttributes attributes);
/* An exported function of another module. Compiling checks that it has the signature and the attributes. One that may
 * throw can only be called through the function "<name>$call" that modules of the C API have for every exported one:
 * its signature is VOID (PTR, PTR), and it takes an array of NautilusScalar and a place for the result. */
NAUTILUS_C_API NautilusIrCallee nautilus_ir_callee_imported(NautilusIrModuleRef module, NautilusStringRef module_name,
                                                            NautilusStringRef name, NautilusType result,
                                                            const NautilusType* params, size_t param_count,
                                                            NautilusIrAttributes attributes);
/* A registered intrinsic, see nautilus_build_call_intrinsic(). */
NAUTILUS_C_API NautilusIrCallee nautilus_ir_callee_intrinsic(NautilusIrModuleRef module, NautilusStringRef name);

/* -- Building: blocks ---------------------------------------------------- */

NAUTILUS_C_API NautilusIrBlock nautilus_ir_entry_block(NautilusIrBuilderRef builder);
/* A new block with parameters of the given types. The order in which blocks are made does not matter. */
NAUTILUS_C_API NautilusIrBlock nautilus_ir_append_block(NautilusIrBuilderRef builder, const NautilusType* params,
                                                        size_t param_count);
/* A new landing pad: where an exception that leaves an instruction goes. It ends in RESUME, which continues the
 * exception, or jumps to another landing pad. */
NAUTILUS_C_API NautilusIrBlock nautilus_ir_append_landing_pad(NautilusIrBuilderRef builder);
NAUTILUS_C_API NautilusIrValue nautilus_ir_block_param(NautilusIrBuilderRef builder, NautilusIrBlock block,
                                                       uint32_t index);
/* Says `attributes` (nautilus/c/common.h) about the loop that `block` is the header of: the block that the back edges
 * of the loop enter. They mean nothing for a block that no back edge enters, and a landing pad has none. */
NAUTILUS_C_API NautilusStatus nautilus_ir_set_loop_attributes(NautilusIrBuilderRef builder, NautilusIrBlock block,
                                                              NautilusLoopAttributes attributes);
/* The following instructions are added to the end of `block`, which must not have a terminator yet. */
NAUTILUS_C_API NautilusStatus nautilus_ir_position_at_end(NautilusIrBuilderRef builder, NautilusIrBlock block);

/* -- Building: instructions ---------------------------------------------- */

NAUTILUS_C_API NautilusIrValue nautilus_ir_const_int(NautilusIrBuilderRef builder, NautilusType type, int64_t value);
NAUTILUS_C_API NautilusIrValue nautilus_ir_const_float(NautilusIrBuilderRef builder, NautilusType type, double value);
NAUTILUS_C_API NautilusIrValue nautilus_ir_const_bool(NautilusIrBuilderRef builder, bool value);
/* A constant of the type of a plugin, from its bytes in memory. `size` must be the size of the type. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_const_bytes(NautilusIrBuilderRef builder, NautilusType type,
                                                       const void* bytes, size_t size);

/* An operation from ADD to SELECT (not a checked division), or a STORE (pointer, value). The result has the type of the
 * first operand that is not the condition of a SELECT; that of CMP is BOOL. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_op(NautilusIrBuilderRef builder, NautilusIrOp op, uint32_t flags,
                                                    const NautilusIrValue* operands, size_t operand_count);
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_compare(NautilusIrBuilderRef builder, NautilusIrPredicate predicate,
                                                         NautilusIrValue left, NautilusIrValue right);
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_cast(NautilusIrBuilderRef builder, NautilusIrCastKind kind,
                                                      NautilusIrValue value, NautilusType type);
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_load(NautilusIrBuilderRef builder, NautilusType type,
                                                      NautilusIrValue pointer);
/* A DIV or REM of integers that throws on a division by zero and on an overflow. The exception goes to the landing pad
 * `unwind`, or, if that is none, leaves the function. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_checked_div(NautilusIrBuilderRef builder, NautilusIrOp op,
                                                             uint32_t flags, NautilusIrValue left,
                                                             NautilusIrValue right, NautilusIrBlock unwind);
/* The address of `size` bytes that live until the function returns, the same whenever the instruction runs. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_alloca(NautilusIrBuilderRef builder, uint32_t size, uint32_t align);
/* As nautilus_build_data() and nautilus_build_binding(). */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_data(NautilusIrBuilderRef builder, const void* bytes, size_t size,
                                                      uint32_t align);
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_binding(NautilusIrBuilderRef builder, NautilusStringRef name,
                                                         uint32_t size, uint32_t align);
/* The address of host memory or of a native function. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_pointer(NautilusIrBuilderRef builder, NautilusIrSymbol symbol);
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_function_address(NautilusIrBuilderRef builder,
                                                                  NautilusIrCallee callee);
/* Calls `callee`. An exception goes to the landing pad `unwind`, or, if that is none, leaves the function. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_call(NautilusIrBuilderRef builder, NautilusIrCallee callee,
                                                      const NautilusIrValue* args, size_t arg_count,
                                                      NautilusIrBlock unwind);
/* Calls the function at the address `target` with the signature, attributes and thunk of `callee`, a native one without
 * a target. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_call_indirect(NautilusIrBuilderRef builder, NautilusIrCallee callee,
                                                               NautilusIrValue target, const NautilusIrValue* args,
                                                               size_t arg_count, NautilusIrBlock unwind);
/* An operation of a plugin whose operands are values. `result` is the type of its result, or VOID. */
NAUTILUS_C_API NautilusIrValue nautilus_ir_build_extension(NautilusIrBuilderRef builder, NautilusStringRef name,
                                                           NautilusType result, uint32_t flags,
                                                           const NautilusIrValue* operands, size_t operand_count);

/* The terminators, which end the current block. The arguments become the parameters of the block that is jumped to. */
NAUTILUS_C_API NautilusStatus nautilus_ir_build_br(NautilusIrBuilderRef builder, NautilusIrBlock target,
                                                   const NautilusIrValue* args, size_t arg_count);
NAUTILUS_C_API NautilusStatus nautilus_ir_build_cond_br(NautilusIrBuilderRef builder, NautilusIrValue condition,
                                                        NautilusIrBlock true_target, const NautilusIrValue* true_args,
                                                        size_t true_arg_count, NautilusIrBlock false_target,
                                                        const NautilusIrValue* false_args, size_t false_arg_count);
/* Returns `value`, which is all-zero in a function without a result. */
NAUTILUS_C_API NautilusStatus nautilus_ir_build_ret(NautilusIrBuilderRef builder, NautilusIrValue value);
NAUTILUS_C_API NautilusStatus nautilus_ir_build_resume(NautilusIrBuilderRef builder);

/* -- Inspection of a finished module ------------------------------------- */

/* The functions that return a list copy at most `capacity` of its elements to `out` and return how many there are; with
 * a capacity of 0, `out` may be NULL. A function that is given an invalid handle returns 0, an empty string or an
 * all-zero handle, and sets the last error. Strings are borrowed from the module and valid for its current revision. */

NAUTILUS_C_API NautilusStringRef nautilus_ir_module_name(NautilusIrModuleRef module);

NAUTILUS_C_API size_t nautilus_ir_functions(NautilusIrModuleRef module, NautilusIrFunction* out, size_t capacity);
/* The function `name`, or an all-zero handle if there is none. */
NAUTILUS_C_API NautilusIrFunction nautilus_ir_find_function(NautilusIrModuleRef module, NautilusStringRef name);
NAUTILUS_C_API NautilusStringRef nautilus_ir_function_name(NautilusIrModuleRef module, NautilusIrFunction function);
NAUTILUS_C_API NautilusLinkage nautilus_ir_function_linkage(NautilusIrModuleRef module, NautilusIrFunction function);
NAUTILUS_C_API NautilusIrAttributes nautilus_ir_function_attributes(NautilusIrModuleRef module,
                                                                    NautilusIrFunction function);
NAUTILUS_C_API NautilusType nautilus_ir_function_result(NautilusIrModuleRef module, NautilusIrFunction function);
NAUTILUS_C_API size_t nautilus_ir_function_params(NautilusIrModuleRef module, NautilusIrFunction function,
                                                  NautilusType* out, size_t capacity);

/* The blocks in their order: the entry block first, landing pads last. */
NAUTILUS_C_API size_t nautilus_ir_blocks(NautilusIrModuleRef module, NautilusIrFunction function, NautilusIrBlock* out,
                                         size_t capacity);
NAUTILUS_C_API bool nautilus_ir_block_is_landing_pad(NautilusIrModuleRef module, NautilusIrBlock block);
/* What the author of the loop that the block is the header of said about it, or NAUTILUS_LOOP_NONE. */
NAUTILUS_C_API NautilusLoopAttributes nautilus_ir_block_loop_attributes(NautilusIrModuleRef module,
                                                                        NautilusIrBlock block);
/* The parameters of the block, its instructions, and its terminator. */
NAUTILUS_C_API size_t nautilus_ir_instructions(NautilusIrModuleRef module, NautilusIrBlock block, NautilusIrValue* out,
                                               size_t capacity);

NAUTILUS_C_API NautilusIrOp nautilus_ir_value_op(NautilusIrModuleRef module, NautilusIrValue value);
/* VOID for an instruction without a result. */
NAUTILUS_C_API NautilusType nautilus_ir_value_type(NautilusIrModuleRef module, NautilusIrValue value);
/* The NautilusIrPredicate of a CMP, the NautilusIrCastKind of a CAST, NAUTILUS_IR_FLAG_* of a DIV, REM and SHR. */
NAUTILUS_C_API uint32_t nautilus_ir_value_flags(NautilusIrModuleRef module, NautilusIrValue value);
/* The operands that are values: the address of a load, the arguments of a call (after the target of an indirect one),
 * the condition of a branch, but not its arguments. */
NAUTILUS_C_API size_t nautilus_ir_value_operands(NautilusIrModuleRef module, NautilusIrValue value,
                                                 NautilusIrValue* out, size_t capacity);
/* The bits of a constant, zero-extended to 64. Not for the types of plugins. */
NAUTILUS_C_API uint64_t nautilus_ir_constant_bits(NautilusIrModuleRef module, NautilusIrValue value);
/* The bytes of a constant of any type as they are in memory. Copies at most `capacity` and returns the size of the
 * type. */
NAUTILUS_C_API size_t nautilus_ir_constant_bytes(NautilusIrModuleRef module, NautilusIrValue value, void* out,
                                                 size_t capacity);

/* The blocks that a BR (one) or CONDBR (true, false) jumps to, and what it passes to the parameters of each. */
NAUTILUS_C_API size_t nautilus_ir_successors(NautilusIrModuleRef module, NautilusIrValue terminator,
                                             NautilusIrBlock* out, size_t capacity);
NAUTILUS_C_API size_t nautilus_ir_successor_args(NautilusIrModuleRef module, NautilusIrValue terminator,
                                                 size_t successor, NautilusIrValue* out, size_t capacity);
/* The landing pad of a call or a checked division, or an all-zero handle. */
NAUTILUS_C_API NautilusIrBlock nautilus_ir_unwind_block(NautilusIrModuleRef module, NautilusIrValue value);

/* The callee of a CALL or FUNCADDR. */
NAUTILUS_C_API NautilusIrCallee nautilus_ir_value_callee(NautilusIrModuleRef module, NautilusIrValue value);
NAUTILUS_C_API NautilusIrCalleeKind nautilus_ir_callee_kind(NautilusIrModuleRef module, NautilusIrCallee callee);
/* The name of the function, or an empty string for a native one that is known by its address. */
NAUTILUS_C_API NautilusStringRef nautilus_ir_callee_name(NautilusIrModuleRef module, NautilusIrCallee callee);
/* The module that an imported function is from; empty for other kinds. */
NAUTILUS_C_API NautilusStringRef nautilus_ir_callee_module(NautilusIrModuleRef module, NautilusIrCallee callee);
/* The function that a callee of kind INTERNAL is; an all-zero handle for other kinds. */
NAUTILUS_C_API NautilusIrFunction nautilus_ir_callee_function(NautilusIrModuleRef module, NautilusIrCallee callee);
NAUTILUS_C_API NautilusIrAttributes nautilus_ir_callee_attributes(NautilusIrModuleRef module, NautilusIrCallee callee);
NAUTILUS_C_API NautilusType nautilus_ir_callee_result(NautilusIrModuleRef module, NautilusIrCallee callee);
NAUTILUS_C_API size_t nautilus_ir_callee_params(NautilusIrModuleRef module, NautilusIrCallee callee, NautilusType* out,
                                                size_t capacity);

/* The name of what an instruction refers to: the binding of a BIND_ADDR, the object of a PTR_CONST if it is known by
 * name, the operation of an EXTENSION. Empty for others. */
NAUTILUS_C_API NautilusStringRef nautilus_ir_symbol_name(NautilusIrModuleRef module, NautilusIrValue value);
/* The bytes of a DATA_ADDR, or their number for an ALLOCA and a BIND_ADDR, which returns NULL. `size` and `align` may
 * be NULL. */
NAUTILUS_C_API const void* nautilus_ir_memory(NautilusIrModuleRef module, NautilusIrValue value, size_t* size,
                                              uint32_t* align);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_IR_H */
