#include "CApiPrograms.h"
#include <inttypes.h>
#include <stdio.h>

static NautilusFunctionRef binary_function(NautilusModuleRef module, const char* name, NautilusLinkage linkage) {
	const NautilusType params[] = {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64};
	return nautilus_module_add_function(module, nautilus_string_ref(name), NAUTILUS_TYPE_I64, params, 2, linkage);
}
static NautilusValue i64(NautilusFunctionRef f, int64_t value) {
	return nautilus_build_int(f, NAUTILUS_TYPE_I64, value);
}
static NautilusValue op(NautilusFunctionRef f, NautilusBinaryOp operation, NautilusValue a, NautilusValue b) {
	return nautilus_build_binary(f, operation, a, b);
}
static NautilusValue cmp(NautilusFunctionRef f, NautilusCompareOp operation, NautilusValue a, NautilusValue b) {
	return nautilus_build_compare(f, operation, a, b);
}

/* -- if without else, if / else, nested ifs -- */

static NautilusStatus build_branches(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue result = nautilus_build_variable(f, a);
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_LT, a, b));
	nautilus_build_assign(f, result, op(f, NAUTILUS_OP_SUB, b, a));
	nautilus_end_if(f);
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_GT, result, i64(f, 5)));
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_EQ, b, i64(f, 3)));
	nautilus_build_assign(f, result, i64(f, -1));
	nautilus_begin_else(f);
	nautilus_build_assign(f, result, op(f, NAUTILUS_OP_MUL, result, i64(f, 2)));
	nautilus_end_if(f);
	nautilus_begin_else(f);
	nautilus_build_assign(f, result, op(f, NAUTILUS_OP_ADD, result, b));
	nautilus_end_if(f);
	nautilus_build_return(f, result);
	return nautilus_function_finish(f);
}
static int64_t reference_branches(int64_t a, int64_t b) {
	int64_t result = a;
	if (a < b) {
		result = b - a;
	}
	if (result > 5) {
		if (b == 3) {
			result = -1;
		} else {
			result = result * 2;
		}
	} else {
		result = result + b;
	}
	return result;
}

/* -- both arms return: the end of the function is unreachable -- */

static NautilusStatus build_returns(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_GE, a, b));
	nautilus_build_return(f, op(f, NAUTILUS_OP_XOR, a, b));
	/* unreachable: checked, not recorded */
	nautilus_build_return(f, op(f, NAUTILUS_OP_ADD, a, b));
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_EQ, a, b));
	nautilus_build_return(f, a);
	nautilus_end_if(f);
	nautilus_begin_else(f);
	nautilus_build_return(f, nautilus_build_neg(f, nautilus_build_not(f, b)));
	nautilus_end_if(f);
	return nautilus_function_finish(f);
}
static int64_t reference_returns(int64_t a, int64_t b) {
	return a >= b ? a ^ b : -~b;
}

/* -- a for loop -- */

static NautilusStatus build_sum(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue sum = nautilus_build_variable(f, i64(f, 0));
	const NautilusValue i = nautilus_begin_for(f, a, b, i64(f, 1));
	nautilus_build_assign(f, sum, op(f, NAUTILUS_OP_ADD, sum, op(f, NAUTILUS_OP_MUL, i, i)));
	nautilus_end_for(f);
	nautilus_build_return(f, sum);
	return nautilus_function_finish(f);
}
static int64_t reference_sum(int64_t a, int64_t b) {
	int64_t sum = 0;
	for (int64_t i = a; i < b; i++) {
		sum += i * i;
	}
	return sum;
}

/* -- nested loops with break, continue and return; the step runs on continue -- */

static NautilusStatus build_exits(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue sum = nautilus_build_variable(f, a);
	const NautilusValue i = nautilus_begin_for(f, i64(f, 0), i64(f, 12), i64(f, 1));
	{
		const NautilusValue j = nautilus_begin_for(f, i, i64(f, 20), i64(f, 3));
		/* what is said about a loop changes nothing that it computes */
		nautilus_set_loop_attributes(f, NAUTILUS_LOOP_NO_VECTORIZE | NAUTILUS_LOOP_UNROLL(2));
		nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_EQ, op(f, NAUTILUS_OP_AND, j, i64(f, 3)), i64(f, 1)));
		nautilus_build_continue(f);
		nautilus_end_if(f);
		nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_GT, op(f, NAUTILUS_OP_ADD, i, j), b));
		nautilus_build_break(f);
		nautilus_end_if(f);
		nautilus_build_assign(f, sum, op(f, NAUTILUS_OP_ADD, sum, j));
		nautilus_end_for(f);
	}
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_GT, sum, i64(f, 60)));
	nautilus_build_return(f, op(f, NAUTILUS_OP_SUB, i, sum));
	nautilus_end_if(f);
	nautilus_end_for(f);
	nautilus_build_return(f, sum);
	return nautilus_function_finish(f);
}
static int64_t reference_exits(int64_t a, int64_t b) {
	int64_t sum = a;
	for (int64_t i = 0; i < 12; i++) {
		for (int64_t j = i; j < 20; j += 3) {
			if ((j & 3) == 1) {
				continue;
			}
			if (i + j > b) {
				break;
			}
			sum += j;
		}
		if (sum > 60) {
			return i - sum;
		}
	}
	return sum;
}

/* -- a while loop whose condition computes a value that the body and the step use -- */

static NautilusStatus build_while(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue x = nautilus_build_variable(f, op(f, NAUTILUS_OP_AND, a, i64(f, 1023)));
	const NautilusValue steps = nautilus_build_variable(f, i64(f, 0));
	nautilus_begin_loop(f);
	const NautilusValue rest = op(f, NAUTILUS_OP_SHR, x, i64(f, 1));
	nautilus_loop_while(f, cmp(f, NAUTILUS_CMP_GT, x, i64(f, 0)));
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_EQ, op(f, NAUTILUS_OP_AND, x, i64(f, 1)), i64(f, 0)));
	nautilus_build_continue(f);
	nautilus_end_if(f);
	nautilus_build_assign(f, steps, op(f, NAUTILUS_OP_ADD, steps, rest));
	nautilus_loop_step(f);
	nautilus_build_assign(f, x, rest);
	nautilus_build_assign(f, steps, op(f, NAUTILUS_OP_ADD, steps, b));
	nautilus_set_loop_attributes(f, NAUTILUS_LOOP_VECTORIZE | NAUTILUS_LOOP_NO_OVERLAP);
	nautilus_end_loop(f);
	nautilus_build_return(f, steps);
	return nautilus_function_finish(f);
}
static int64_t reference_while(int64_t a, int64_t b) {
	int64_t steps = 0;
	for (int64_t x = a & 1023; x > 0; x = x >> 1, steps += b) {
		if ((x & 1) == 0) {
			continue;
		}
		steps += x >> 1;
	}
	return steps;
}

/* -- a loop that is left by break only, and one whose body never completes -- */

static NautilusStatus build_forever(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue x = nautilus_build_variable(f, a);
	nautilus_begin_loop(f);
	nautilus_loop_while(f, nautilus_build_bool(f, true));
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_GT, x, i64(f, 50)));
	nautilus_build_break(f);
	nautilus_begin_else(f);
	nautilus_build_assign(f, x, op(f, NAUTILUS_OP_ADD, x, i64(f, 7)));
	nautilus_end_if(f);
	nautilus_end_loop(f);
	nautilus_begin_loop(f);
	nautilus_loop_while(f, cmp(f, NAUTILUS_CMP_GT, b, i64(f, 0)));
	nautilus_build_return(f, op(f, NAUTILUS_OP_SUB, x, b));
	nautilus_loop_step(f);
	nautilus_build_assign(f, x, i64(f, 0));
	nautilus_end_loop(f);
	nautilus_build_return(f, x);
	return nautilus_function_finish(f);
}
static int64_t reference_forever(int64_t a, int64_t b) {
	int64_t x = a;
	while (true) {
		if (x > 50) {
			break;
		}
		x += 7;
	}
	return b > 0 ? x - b : x;
}

/* -- calls: recursion, and two functions that call each other before both exist -- */

static NautilusStatus build_calls(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	NautilusFunctionRef even = binary_function(module, "calls_even", NAUTILUS_LINKAGE_INTERNAL);
	NautilusFunctionRef odd = binary_function(module, "calls_odd", NAUTILUS_LINKAGE_INTERNAL);
	/* interleaved on purpose */
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	NautilusFunctionRef parity[] = {even, odd};
	for (int i = 0; i < 2; i++) {
		NautilusFunctionRef g = parity[i];
		const NautilusValue n = nautilus_build_param(g, 0), depth = nautilus_build_param(g, 1);
		nautilus_begin_if(g, cmp(g, NAUTILUS_CMP_LE, n, i64(g, 0)));
		nautilus_build_return(g, op(g, NAUTILUS_OP_ADD, depth, i64(g, i == 0 ? 1000 : 2000)));
		nautilus_end_if(g);
		const NautilusValue args[] = {op(g, NAUTILUS_OP_SUB, n, i64(g, 1)), op(g, NAUTILUS_OP_ADD, depth, i64(g, 1))};
		nautilus_build_return(g, nautilus_build_call(g, parity[1 - i], args, 2));
	}
	nautilus_begin_if(f, cmp(f, NAUTILUS_CMP_GT, a, i64(f, 20)));
	{
		const NautilusValue args[] = {op(f, NAUTILUS_OP_SUB, a, i64(f, 9)), b};
		nautilus_build_return(f, op(f, NAUTILUS_OP_ADD, nautilus_build_call(f, f, args, 2), i64(f, 1)));
	}
	nautilus_end_if(f);
	{
		const NautilusValue args[] = {a, b};
		nautilus_build_return(f, nautilus_build_call(f, even, args, 2));
	}
	nautilus_function_finish(even);
	nautilus_function_finish(odd);
	return nautilus_function_finish(f);
}
static int64_t reference_calls(int64_t a, int64_t b) {
	int64_t extra = 0;
	while (a > 20) {
		a -= 9;
		extra++;
	}
	int64_t depth = b;
	int even = 1;
	while (a > 0) {
		a--;
		depth++;
		even = !even;
	}
	return depth + (even ? 1000 : 2000) + extra;
}

/* -- native calls with narrow, floating-point and pointer arguments -- */

static int32_t native_mix(int8_t a, uint16_t b, double c, float d, const int64_t* memory, bool flag) {
	return (int32_t) (a + b + (int32_t) c - (int32_t) d + (int32_t) *memory + (flag ? 100 : 0));
}
static void native_store(int64_t* memory, int64_t value) {
	*memory = value;
}

static NautilusStatus build_native(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue slot = nautilus_build_alloca(f, sizeof(int64_t), 8);
	const NautilusValue store_args[] = {slot, op(f, NAUTILUS_OP_ADD, a, i64(f, 5))};
	nautilus_build_call_native(f, (NautilusFunctionPointer) native_store, NAUTILUS_TYPE_VOID, store_args, 2);
	const NautilusValue args[] = {nautilus_build_cast(f, a, NAUTILUS_TYPE_I8),
	                              nautilus_build_cast(f, b, NAUTILUS_TYPE_U16),
	                              nautilus_build_cast(f, a, NAUTILUS_TYPE_F64),
	                              nautilus_build_float(f, NAUTILUS_TYPE_F32, 2.5),
	                              slot,
	                              cmp(f, NAUTILUS_CMP_NE, a, b)};
	const NautilusValue mixed =
	    nautilus_build_call_native(f, (NautilusFunctionPointer) native_mix, NAUTILUS_TYPE_I32, args, 6);
	nautilus_build_return(f, nautilus_build_cast(f, mixed, NAUTILUS_TYPE_I64));
	return nautilus_function_finish(f);
}
static int64_t reference_native(int64_t a, int64_t b) {
	const int64_t memory = a + 5;
	return native_mix((int8_t) a, (uint16_t) b, (double) a, 2.5f, &memory, a != b);
}

/* -- memory: a stack array, filled and read with typed loads and stores -- */

static NautilusStatus build_memory(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue array = nautilus_build_alloca(f, 8 * sizeof(int16_t), 8);
	const NautilusValue i = nautilus_begin_for(f, i64(f, 0), i64(f, 8), i64(f, 1));
	const NautilusValue element =
	    nautilus_build_cast(f, op(f, NAUTILUS_OP_ADD, op(f, NAUTILUS_OP_MUL, a, i), b), NAUTILUS_TYPE_I16);
	nautilus_build_store(f, nautilus_build_offset(f, array, op(f, NAUTILUS_OP_MUL, i, i64(f, 2))), element);
	nautilus_end_for(f);
	const NautilusValue sum = nautilus_build_variable(f, i64(f, 0));
	const NautilusValue at = nautilus_build_variable(f, array);
	const NautilusValue end = nautilus_build_offset(f, array, i64(f, 16));
	nautilus_begin_loop(f);
	nautilus_loop_while(f, cmp(f, NAUTILUS_CMP_NE, at, end));
	/* the same bits read as signed and as unsigned */
	const NautilusValue as_signed = nautilus_build_load(f, NAUTILUS_TYPE_I16, at);
	const NautilusValue as_unsigned = nautilus_build_load(f, NAUTILUS_TYPE_U16, at);
	nautilus_build_assign(f, sum, op(f, NAUTILUS_OP_ADD, sum, nautilus_build_cast(f, as_signed, NAUTILUS_TYPE_I64)));
	nautilus_build_assign(f, sum, op(f, NAUTILUS_OP_XOR, sum, nautilus_build_cast(f, as_unsigned, NAUTILUS_TYPE_I64)));
	nautilus_build_assign(f, at, nautilus_build_offset(f, at, i64(f, 2)));
	nautilus_end_loop(f);
	nautilus_build_return(f, sum);
	return nautilus_function_finish(f);
}
static int64_t reference_memory(int64_t a, int64_t b) {
	int64_t sum = 0;
	for (int64_t i = 0; i < 8; i++) {
		const int16_t element = (int16_t) (a * i + b);
		sum += element;
		sum ^= (uint16_t) element;
	}
	return sum;
}

/* -- signedness, shifts, casts, floats, select, bool logic -- */

static NautilusStatus build_scalars(NautilusModuleRef module, const char* name) {
	NautilusFunctionRef f = binary_function(module, name, NAUTILUS_LINKAGE_EXPORTED);
	const NautilusValue a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
	const NautilusValue ua = nautilus_build_cast(f, a, NAUTILUS_TYPE_U32);
	const NautilusValue ub = nautilus_build_cast(f, b, NAUTILUS_TYPE_U32);
	const NautilusValue seven = nautilus_build_int(f, NAUTILUS_TYPE_U32, 7);
	const NautilusValue unsigned_part = op(f, NAUTILUS_OP_ADD, op(f, NAUTILUS_OP_DIV, ua, seven),
	                                       op(f, NAUTILUS_OP_SHR, ub, nautilus_build_int(f, NAUTILUS_TYPE_U32, 3)));
	const NautilusValue signed_part =
	    op(f, NAUTILUS_OP_ADD, op(f, NAUTILUS_OP_REM, a, i64(f, 7)), op(f, NAUTILUS_OP_SHR, b, i64(f, 2)));
	const NautilusValue less_unsigned = cmp(f, NAUTILUS_CMP_LT, ua, ub);
	const NautilusValue less_signed = cmp(f, NAUTILUS_CMP_LT, a, b);
	const NautilusValue differ = op(f, NAUTILUS_OP_XOR, less_unsigned, less_signed);
	const NautilusValue half = op(f, NAUTILUS_OP_DIV, nautilus_build_cast(f, a, NAUTILUS_TYPE_F64),
	                              nautilus_build_float(f, NAUTILUS_TYPE_F64, 2.0));
	const NautilusValue scaled =
	    nautilus_build_neg(f, op(f, NAUTILUS_OP_SUB, half, nautilus_build_float(f, NAUTILUS_TYPE_F64, 0.75)));
	const NautilusValue sum =
	    op(f, NAUTILUS_OP_ADD, nautilus_build_cast(f, unsigned_part, NAUTILUS_TYPE_I64),
	       op(f, NAUTILUS_OP_ADD, signed_part, nautilus_build_cast(f, scaled, NAUTILUS_TYPE_I64)));
	const NautilusValue logic =
	    op(f, NAUTILUS_OP_OR, op(f, NAUTILUS_OP_AND, less_signed, nautilus_build_not(f, differ)),
	       cmp(f, NAUTILUS_CMP_EQ, a, i64(f, 0)));
	nautilus_build_return(
	    f, nautilus_build_select(f, logic, sum,
	                             op(f, NAUTILUS_OP_SHL, sum, nautilus_build_cast(f, differ, NAUTILUS_TYPE_I64))));
	return nautilus_function_finish(f);
}
static int64_t reference_scalars(int64_t a, int64_t b) {
	const uint32_t ua = (uint32_t) a, ub = (uint32_t) b;
	const uint32_t unsigned_part = ua / 7u + (ub >> 3);
	const int64_t signed_part = a % 7 + (b >> 2);
	const bool differ = (ua < ub) != (a < b);
	const double scaled = -((double) a / 2.0 - 0.75);
	const int64_t sum = (int64_t) unsigned_part + signed_part + (int64_t) scaled;
	return ((a < b) && !differ) || a == 0 ? sum : (int64_t) ((uint64_t) sum << (differ ? 1 : 0));
}

const CApiProgram c_api_programs[] = {
    {"branches", build_branches, reference_branches},
    {"returns", build_returns, reference_returns},
    {"sum", build_sum, reference_sum},
    {"exits", build_exits, reference_exits},
    {"while", build_while, reference_while},
    {"forever", build_forever, reference_forever},
    {"calls", build_calls, reference_calls},
    {"native", build_native, reference_native},
    {"memory", build_memory, reference_memory},
    {"scalars", build_scalars, reference_scalars},
};
const size_t c_api_program_count = sizeof(c_api_programs) / sizeof(c_api_programs[0]);

static int report(const char* what) {
	const NautilusStringRef message = nautilus_last_error_message();
	printf("%s: %.*s\n", what, (int) message.length, message.data);
	return 1;
}

int c_api_check_programs(NautilusOptionsRef options) {
	static const int64_t arguments[] = {-70, -9, -1, 0, 1, 2, 3, 8, 13, 40, 77};
	const size_t argument_count = sizeof(arguments) / sizeof(arguments[0]);
	int failures = 0;
	NautilusEngineRef engine = nautilus_engine_create(options);
	NautilusModuleRef module = nautilus_module_create();
	for (size_t p = 0; p < c_api_program_count; p++) {
		if (c_api_programs[p].build(module, c_api_programs[p].name) != NAUTILUS_OK) {
			failures += report(c_api_programs[p].name);
		}
	}
	NautilusExecutableRef executable = nautilus_engine_compile(engine, module, NULL);
	if (executable == NULL) {
		failures += report("compile");
	}
	/* the executable needs neither of them */
	nautilus_module_dispose(module);
	nautilus_engine_dispose(engine);
	for (size_t p = 0; p < c_api_program_count && executable != NULL; p++) {
		const CApiProgram* program = &c_api_programs[p];
		const NautilusStringRef name = nautilus_string_ref(program->name);
		/* a function that may throw has no raw pointer */
		NautilusFunctionPointer pointer = NULL;
		const NautilusStatus pointer_status = nautilus_executable_function_pointer(executable, name, &pointer);
		if (pointer_status != NAUTILUS_OK) {
			failures += report(program->name);
			continue;
		}
		int64_t (*function)(int64_t, int64_t) = (int64_t (*)(int64_t, int64_t)) pointer;
		for (size_t i = 0; i < argument_count; i++) {
			for (size_t j = 0; j < argument_count; j++) {
				const int64_t a = arguments[i], b = arguments[j];
				const int64_t expected = program->reference(a, b);
				const NautilusScalar args[] = {nautilus_scalar_i64(a), nautilus_scalar_i64(b)};
				NautilusScalar result;
				if (nautilus_executable_call(executable, name, args, 2, &result) != NAUTILUS_OK) {
					failures += report(program->name);
					continue;
				}
				const int64_t direct = function(a, b);
				if (result.type != NAUTILUS_TYPE_I64 || result.as.i64 != expected || direct != expected) {
					printf("%s(%" PRId64 ", %" PRId64 "): %" PRId64 " and %" PRId64 ", expected %" PRId64 "\n",
					       program->name, a, b, result.as.i64, direct, expected);
					failures++;
				}
			}
		}
	}
	nautilus_executable_dispose(executable);
	return failures;
}
