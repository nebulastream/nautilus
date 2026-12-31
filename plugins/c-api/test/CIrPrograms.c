#include "CApiPrograms.h"
#include "nautilus/c/ir.h"
#include <inttypes.h>
#include <stdio.h>

static const NautilusType pair[] = {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64};
static const NautilusType triple[] = {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64};
static const NautilusIrBlock nowhere = {0, 0};

static NautilusIrBuilderRef binary_function(NautilusIrModuleRef module, const char* name, NautilusLinkage linkage) {
	return nautilus_ir_add_function(module, nautilus_string_ref(name), NAUTILUS_TYPE_I64, pair, 2, linkage,
	                                NAUTILUS_IR_ATTR_NO_UNWIND);
}
static NautilusIrValue param(NautilusIrBuilderRef b, uint32_t index) {
	return nautilus_ir_block_param(b, nautilus_ir_entry_block(b), index);
}
static NautilusIrValue i64(NautilusIrBuilderRef b, int64_t value) {
	return nautilus_ir_const_int(b, NAUTILUS_TYPE_I64, value);
}
static NautilusIrValue op(NautilusIrBuilderRef b, NautilusIrOp operation, NautilusIrValue left, NautilusIrValue right) {
	const NautilusIrValue operands[] = {left, right};
	return nautilus_ir_build_op(b, operation, 0, operands, 2);
}
static NautilusIrValue offset(NautilusIrBuilderRef b, NautilusIrValue base, NautilusIrValue index) {
	return op(b, NAUTILUS_IR_OP_ADD, base, op(b, NAUTILUS_IR_OP_MUL, index, i64(b, 8)));
}

/* -- the example of ir.h -- */

static NautilusIrBuilderRef add_magnitude(NautilusIrModuleRef module) {
	const NautilusType params[] = {NAUTILUS_TYPE_I64};
	NautilusIrBuilderRef b = nautilus_ir_add_function(module, nautilus_string_ref("magnitude"), NAUTILUS_TYPE_I64,
	                                                  params, 1, NAUTILUS_LINKAGE_INTERNAL, NAUTILUS_IR_ATTR_NO_UNWIND);
	const NautilusIrBlock negative = nautilus_ir_append_block(b, NULL, 0);
	const NautilusIrBlock done = nautilus_ir_append_block(b, params, 1);
	const NautilusIrValue a = param(b, 0), zero = i64(b, 0);
	nautilus_ir_build_cond_br(b, nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_LT, a, zero), negative, NULL, 0, done, &a,
	                          1);
	nautilus_ir_position_at_end(b, negative);
	const NautilusIrValue negated = op(b, NAUTILUS_IR_OP_SUB, zero, a);
	nautilus_ir_build_br(b, done, &negated, 1);
	nautilus_ir_position_at_end(b, done);
	nautilus_ir_build_ret(b, nautilus_ir_block_param(b, done, 0));
	return b;
}

/* -- a loop, whose blocks are made in an order that is not the order they are run in -- */

static void build_gcd(NautilusIrModuleRef module) {
	NautilusIrBuilderRef magnitude = add_magnitude(module);
	NautilusIrBuilderRef b = binary_function(module, "gcd", NAUTILUS_LINKAGE_EXPORTED);
	const NautilusIrCallee callee = nautilus_ir_callee_internal(module, magnitude);
	const NautilusIrBlock done = nautilus_ir_append_block(b, NULL, 0);
	const NautilusIrBlock body = nautilus_ir_append_block(b, NULL, 0);
	const NautilusIrBlock unused = nautilus_ir_append_block(b, NULL, 0);
	const NautilusIrBlock header = nautilus_ir_append_block(b, pair, 2);
	const NautilusIrValue a = param(b, 0), other = param(b, 1);
	NautilusIrValue start[2];
	start[0] = nautilus_ir_build_call(b, callee, &a, 1, nowhere);
	start[1] = nautilus_ir_build_call(b, callee, &other, 1, nowhere);
	nautilus_ir_build_br(b, header, start, 2);
	nautilus_ir_position_at_end(b, done);
	const NautilusIrValue x = nautilus_ir_block_param(b, header, 0), y = nautilus_ir_block_param(b, header, 1);
	nautilus_ir_build_ret(b, x);
	nautilus_ir_position_at_end(b, unused);
	nautilus_ir_build_br(b, done, NULL, 0);
	nautilus_ir_position_at_end(b, header);
	nautilus_ir_set_loop_attributes(b, header, NAUTILUS_LOOP_NO_VECTORIZE | NAUTILUS_LOOP_UNROLL(2));
	nautilus_ir_build_cond_br(b, nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_EQ, y, i64(b, 0)), done, NULL, 0, body,
	                          NULL, 0);
	nautilus_ir_position_at_end(b, body);
	const NautilusIrValue next[] = {y, op(b, NAUTILUS_IR_OP_REM, x, y)};
	nautilus_ir_build_br(b, header, next, 2);
}
static int64_t reference_gcd(int64_t a, int64_t b) {
	a = a < 0 ? -a : a;
	b = b < 0 ? -b : b;
	while (b != 0) {
		const int64_t rest = a % b;
		a = b;
		b = rest;
	}
	return a;
}

/* -- nested loops over constant data and the stack: the inner one is left early -- */

static const int64_t weights[] = {3, -1, 4, 1};

static void build_weighted(NautilusIrModuleRef module) {
	NautilusIrBuilderRef b = binary_function(module, "weighted", NAUTILUS_LINKAGE_EXPORTED);
	const NautilusIrBlock outer = nautilus_ir_append_block(b, pair, 2);   /* i, sum */
	const NautilusIrBlock end = nautilus_ir_append_block(b, NULL, 0);     /* of the outer loop */
	const NautilusIrBlock enter = nautilus_ir_append_block(b, NULL, 0);   /* the inner one */
	const NautilusIrBlock inner = nautilus_ir_append_block(b, triple, 2); /* j, sum */
	const NautilusIrBlock next = nautilus_ir_append_block(b, triple, 1);  /* sum */
	const NautilusIrBlock body = nautilus_ir_append_block(b, NULL, 0);
	const NautilusIrBlock add = nautilus_ir_append_block(b, NULL, 0);
	const NautilusIrValue zero = i64(b, 0), four = i64(b, 4);
	const NautilusIrValue copy = nautilus_ir_build_alloca(b, sizeof(int64_t), 8);
	const NautilusIrValue data = nautilus_ir_build_data(b, weights, sizeof(weights), 8);
	const NautilusIrValue store[] = {copy, param(b, 1)};
	nautilus_ir_build_op(b, NAUTILUS_IR_OP_STORE, 0, store, 2);
	const NautilusIrValue start[] = {zero, param(b, 0)};
	nautilus_ir_build_br(b, outer, start, 2);

	nautilus_ir_position_at_end(b, outer);
	const NautilusIrValue i = nautilus_ir_block_param(b, outer, 0);
	nautilus_ir_build_cond_br(b, nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_ULT, i, four), enter, NULL, 0, end, NULL,
	                          0);
	nautilus_ir_position_at_end(b, enter);
	const NautilusIrValue weight = nautilus_ir_build_load(b, NAUTILUS_TYPE_I64, offset(b, data, i));
	const NautilusIrValue first[] = {zero, nautilus_ir_block_param(b, outer, 1)};
	nautilus_ir_build_br(b, inner, first, 2);

	nautilus_ir_position_at_end(b, inner);
	const NautilusIrValue j = nautilus_ir_block_param(b, inner, 0), sum = nautilus_ir_block_param(b, inner, 1);
	nautilus_ir_build_cond_br(b, nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_LE, j, i), body, NULL, 0, next, &sum, 1);
	nautilus_ir_position_at_end(b, body);
	const NautilusIrValue limit = nautilus_ir_build_load(b, NAUTILUS_TYPE_I64, copy);
	nautilus_ir_build_cond_br(b, nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_GT, sum, limit), next, &limit, 1, add,
	                          NULL, 0);
	nautilus_ir_position_at_end(b, add);
	const NautilusIrValue again[] = {op(b, NAUTILUS_IR_OP_ADD, j, i64(b, 1)), op(b, NAUTILUS_IR_OP_ADD, sum, weight)};
	nautilus_ir_build_br(b, inner, again, 2);

	nautilus_ir_position_at_end(b, next);
	const NautilusIrValue step[] = {op(b, NAUTILUS_IR_OP_ADD, i, i64(b, 1)), nautilus_ir_block_param(b, next, 0)};
	nautilus_ir_build_br(b, outer, step, 2);
	nautilus_ir_position_at_end(b, end);
	nautilus_ir_build_ret(b, nautilus_ir_block_param(b, outer, 1));
}
static int64_t reference_weighted(int64_t a, int64_t b) {
	int64_t sum = a;
	for (int64_t i = 0; i < 4; ++i) {
		for (int64_t j = 0; j <= i; ++j) {
			if (sum > b) {
				sum = b;
				break;
			}
			sum += weights[i];
		}
	}
	return sum;
}

/* -- conversions, a select and an unsigned shift -- */

static void build_convert(NautilusIrModuleRef module) {
	NautilusIrBuilderRef b = binary_function(module, "convert", NAUTILUS_LINKAGE_EXPORTED);
	const NautilusIrValue a = param(b, 0), other = param(b, 1);
	const NautilusIrValue narrow = nautilus_ir_build_cast(b, NAUTILUS_IR_CAST_TRUNC, a, NAUTILUS_TYPE_U8);
	const NautilusIrValue wide = nautilus_ir_build_cast(b, NAUTILUS_IR_CAST_ZEXT, narrow, NAUTILUS_TYPE_I64);
	const NautilusIrValue real = nautilus_ir_build_cast(b, NAUTILUS_IR_CAST_SITOFP, other, NAUTILUS_TYPE_F64);
	const NautilusIrValue half = op(b, NAUTILUS_IR_OP_MUL, real, nautilus_ir_const_float(b, NAUTILUS_TYPE_F64, 0.5));
	const NautilusIrValue rounded = nautilus_ir_build_cast(b, NAUTILUS_IR_CAST_FPTOSI, half, NAUTILUS_TYPE_I64);
	const NautilusIrValue shift[] = {a, i64(b, 60)};
	const NautilusIrValue high = nautilus_ir_build_op(b, NAUTILUS_IR_OP_SHR, NAUTILUS_IR_FLAG_UNSIGNED, shift, 2);
	const NautilusIrValue select[] = {nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_GE, wide, rounded), high, rounded};
	nautilus_ir_build_ret(
	    b, op(b, NAUTILUS_IR_OP_ADD, wide, nautilus_ir_build_op(b, NAUTILUS_IR_OP_SELECT, 0, select, 3)));
}
static int64_t reference_convert(int64_t a, int64_t b) {
	const int64_t wide = (uint8_t) a, rounded = (int64_t) ((double) b * 0.5);
	return wide + (wide >= rounded ? (int64_t) ((uint64_t) a >> 60) : rounded);
}

static const struct {
	const char* name;
	void (*build)(NautilusIrModuleRef module);
	int64_t (*reference)(int64_t a, int64_t b);
} programs[] = {
    {"gcd", build_gcd, reference_gcd},
    {"weighted", build_weighted, reference_weighted},
    {"convert", build_convert, reference_convert},
};
enum { PROGRAM_COUNT = sizeof(programs) / sizeof(programs[0]) };

NautilusStatus c_api_build_ir_programs(NautilusIrModuleRef module) {
	for (size_t p = 0; p < PROGRAM_COUNT; ++p) {
		programs[p].build(module);
	}
	return nautilus_ir_module_finish(module);
}

int c_api_check_ir_programs(NautilusOptionsRef options, NautilusIrModuleRef module) {
	int failures = 0;
	NautilusEngineRef engine = nautilus_engine_create(options);
	NautilusExecutableRef executable = nautilus_ir_compile(engine, module, NULL);
	if (executable == NULL) {
		printf("%s\n", nautilus_last_error_message().data);
		++failures;
	}
	for (size_t p = 0; executable != NULL && p < PROGRAM_COUNT; ++p) {
		for (int64_t a = -12; a <= 12; ++a) {
			for (int64_t b = -12; b <= 12; ++b) {
				const NautilusScalar args[] = {nautilus_scalar_i64(a), nautilus_scalar_i64(b)};
				NautilusScalar result;
				const NautilusStatus status =
				    nautilus_executable_call(executable, nautilus_string_ref(programs[p].name), args, 2, &result);
				if (status != NAUTILUS_OK || result.as.i64 != programs[p].reference(a, b)) {
					printf("%s(%" PRId64 ", %" PRId64 "): status %d, %" PRId64 " instead of %" PRId64 "\n",
					       programs[p].name, a, b, (int) status, status == NAUTILUS_OK ? result.as.i64 : 0,
					       programs[p].reference(a, b));
					++failures;
				}
			}
		}
	}
	nautilus_executable_dispose(executable);
	nautilus_engine_dispose(engine);
	return failures;
}
