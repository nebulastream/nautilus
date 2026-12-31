#include "CApiPrograms.h"
#include "CApiTestUtil.hpp"
#include "PairLowering.hpp"
#include "nautilus/c/image.h"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>

/// nautilus/c/ir.h: modules built, read and changed at the SSA level.
namespace nautilus::capi::test {

namespace {

constexpr auto I64 = NAUTILUS_TYPE_I64;
constexpr auto PTR = NAUTILUS_TYPE_PTR;
constexpr NautilusIrBlock NOWHERE {0, 0};
constexpr NautilusIrValue NOTHING {0, 0};

using IrModule = std::unique_ptr<std::remove_pointer_t<NautilusIrModuleRef>, Disposer<nautilus_ir_module_dispose>>;

std::string text(NautilusStringRef ref) {
	return {ref.data, ref.length};
}
std::string diagnostic() {
	return text(nautilus_last_error_diagnostic());
}
std::string take(NautilusString string) {
	std::string result(string.data, string.length);
	nautilus_string_dispose(string);
	return result;
}
std::string print(const IrModule& module) {
	NautilusString out {};
	REQUIRE(nautilus_ir_print(module.get(), &out) == NAUTILUS_OK);
	return take(out);
}
std::string hashOf(const IrModule& module, NautilusOptionsRef options = nullptr) {
	NautilusString out {};
	REQUIRE(nautilus_ir_hash(module.get(), options, &out) == NAUTILUS_OK);
	return take(out);
}
std::vector<uint8_t> save(const IrModule& module, NautilusSymbolNamer namer = nullptr) {
	NautilusBytes bytes {};
	REQUIRE(nautilus_ir_save(module.get(), namer, nullptr, &bytes) == NAUTILUS_OK);
	std::vector<uint8_t> image(bytes.data, bytes.data + bytes.length);
	nautilus_bytes_dispose(bytes);
	return image;
}

NautilusIrBuilderRef add(const IrModule& module, const char* name, NautilusType result,
                         const std::vector<NautilusType>& params, NautilusIrAttributes attributes = 0,
                         NautilusLinkage linkage = NAUTILUS_LINKAGE_EXPORTED) {
	return nautilus_ir_add_function(module.get(), str(name), result, params.data(), params.size(), linkage, attributes);
}
NautilusIrValue param(NautilusIrBuilderRef b, uint32_t index) {
	return nautilus_ir_block_param(b, nautilus_ir_entry_block(b), index);
}
NautilusIrValue binary(NautilusIrBuilderRef b, NautilusIrOp op, NautilusIrValue left, NautilusIrValue right) {
	const NautilusIrValue operands[] = {left, right};
	return nautilus_ir_build_op(b, op, 0, operands, 2);
}

/// All elements of a list of the API.
template <typename T, typename F>
std::vector<T> list(F&& function) {
	std::vector<T> elements(function(static_cast<T*>(nullptr), size_t {0}));
	CHECK(function(elements.data(), elements.size()) == elements.size());
	return elements;
}
std::vector<NautilusIrBlock> blocksOf(const IrModule& m, NautilusIrFunction f) {
	return list<NautilusIrBlock>([&](auto* out, size_t n) { return nautilus_ir_blocks(m.get(), f, out, n); });
}
std::vector<NautilusIrValue> instructionsOf(const IrModule& m, NautilusIrBlock b) {
	return list<NautilusIrValue>([&](auto* out, size_t n) { return nautilus_ir_instructions(m.get(), b, out, n); });
}
std::vector<NautilusIrValue> operandsOf(const IrModule& m, NautilusIrValue v) {
	return list<NautilusIrValue>([&](auto* out, size_t n) { return nautilus_ir_value_operands(m.get(), v, out, n); });
}
std::vector<NautilusIrBlock> successorsOf(const IrModule& m, NautilusIrValue v) {
	return list<NautilusIrBlock>([&](auto* out, size_t n) { return nautilus_ir_successors(m.get(), v, out, n); });
}
std::vector<NautilusIrValue> argsOf(const IrModule& m, NautilusIrValue v, size_t s) {
	return list<NautilusIrValue>(
	    [&](auto* out, size_t n) { return nautilus_ir_successor_args(m.get(), v, s, out, n); });
}
template <typename Handle>
bool same(Handle a, Handle b) {
	return a.id == b.id && a.revision == b.revision;
}
/// The first instruction of the function @p name with the operation @p op.
NautilusIrValue find(const IrModule& m, const char* name, NautilusIrOp op) {
	const auto f = nautilus_ir_find_function(m.get(), str(name));
	for (const auto block : blocksOf(m, f)) {
		for (const auto value : instructionsOf(m, block)) {
			if (nautilus_ir_value_op(m.get(), value) == op) {
				return value;
			}
		}
	}
	return NOTHING;
}

NautilusStatus call(const Executable& executable, const char* name, const std::vector<NautilusScalar>& args,
                    NautilusScalar& result) {
	return nautilus_executable_call(executable.get(), str(name), args.data(), args.size(), &result);
}

int64_t addOne(int64_t x) {
	return x + 1;
}
int64_t throwIfNegative(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("thrown by C++");
	}
	return x + 2;
}
int cleanups = 0;
void cleanup() {
	++cleanups;
}
template <typename R, typename... Args>
NautilusIrSymbol symbol(R (*f)(Args...)) {
	return nautilus_ir_address(reinterpret_cast<const void*>(f));
}
const auto throwThunk = symbol(&compiler::captureThrowingCall<int64_t, int64_t>);

NautilusStringRef nameAddOne(void*, const void* address) {
	return address == reinterpret_cast<const void*>(&addOne) ? str("addOne") : NautilusStringRef {nullptr, 0};
}
void* findAddOne(void*, NautilusStringRef name) {
	return text(name) == "addOne" ? reinterpret_cast<void*>(&addOne) : nullptr;
}

struct alignas(16) Pair {
	int64_t first, second;
};
void makePair(Pair* out, int64_t first, int64_t second) {
	*out = {first, second};
}
void addPair(Pair* out, const Pair* a, const Pair* b) {
	*out = {a->first + b->first, a->second + b->second};
}
int64_t sumPair(const Pair* a) {
	return a->first + a->second;
}
int64_t sumAll(int64_t a, int64_t b, int64_t c) {
	return a + b + c;
}

const PairExtension pairExtension = [] {
	auto& registry = ext::ExtensionRegistry::instance();
	PairExtension pair {};
	ext::TypeInfo type;
	type.name = "captest.pair";
	type.size = type.align = 16;
	pair.type = static_cast<nir::TypeId>(registry.registerType(type));
	const auto operation = [&](const char* name, void* fallback, nir::TypeId result, std::vector<nir::TypeId> types) {
		const auto operands = types.size();
		ext::ExtOpInfo op;
		op.nativeFallback = fallback;
		op.name = name;
		op.sig.operands = static_cast<uint8_t>(operands);
		op.sig.result = result;
		op.sig.operandTypes = std::move(types);
		if (operands <= 2) {
			op.shape.a = ext::FieldKind::Value;
			op.shape.b = operands == 2 ? ext::FieldKind::Value : ext::FieldKind::Unused;
		} else {
			op.shape.c = ext::FieldKind::List;
			op.shape.group = {ext::WordKind::Value};
		}
		return registry.registerOp(op);
	};
	const auto word = nir::TypeId::I64;
	pair.make = operation("captest.make_pair", reinterpret_cast<void*>(&makePair), pair.type, {word, word});
	pair.add = operation("captest.add_pair", reinterpret_cast<void*>(&addPair), pair.type, {pair.type, pair.type});
	pair.sum = operation("captest.sum_pair", reinterpret_cast<void*>(&sumPair), word, {pair.type});
	pair.sumAll = operation("captest.sum_all", reinterpret_cast<void*>(&sumAll), word, {word, word, word});
#ifdef ENABLE_MLIR_BACKEND
	registerPairLowering(pair);
#endif
	return pair;
}();

int testRegistrations = [] {
	ext::registerIntrinsicFor("captest.ir_add_one", &addOne, NAUTILUS_IR_ATTR_NO_UNWIND, ext::Owner::Plugin);
	return 0;
}();

IrModule buildPrograms() {
	IrModule module(nautilus_ir_module_create());
	const auto status = c_api_build_ir_programs(module.get());
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);
	return module;
}

/// A function `f` with the body that @p build adds, and what finishing the module says.
template <typename F>
NautilusStatus finishWith(F&& build) {
	const IrModule module(nautilus_ir_module_create());
	const auto b = add(module, "f", I64, {I64, I64});
	build(module.get(), b);
	const auto status = nautilus_ir_module_finish(module.get());
	// the failure stays: a module that did not verify can be neither compiled nor saved
	if (status != NAUTILUS_OK) {
		const auto message = lastError();
		const auto code = diagnostic();
		NautilusBytes bytes {};
		CHECK(nautilus_ir_save(module.get(), nullptr, nullptr, &bytes) == status);
		CHECK(lastError() == message);
		CHECK(diagnostic() == code);
	}
	return status;
}

} // namespace

TEST_CASE("C API: programs built at the SSA level", "[c-api][ir]") {
	const auto module = buildPrograms();
	const auto original = print(module);
	const IrModule parsed(nautilus_ir_parse(str(original.c_str())));
	INFO(lastError());
	REQUIRE(parsed != nullptr);
	CHECK(print(parsed) == original);
	const auto image = save(module);
	const IrModule loaded(nautilus_ir_load(image.data(), image.size()));
	REQUIRE(loaded != nullptr);
	const IrModule optimized(nautilus_ir_parse(str(original.c_str())));
	REQUIRE(nautilus_ir_optimize(optimized.get(), nullptr) == NAUTILUS_OK);
	CHECK(print(optimized) != original);
	const IrModule canonical(nautilus_ir_parse(str(original.c_str())));
	REQUIRE(nautilus_ir_canonicalize(canonical.get()) == NAUTILUS_OK);

	CHECK(hashOf(module).size() == 32);
	CHECK(hashOf(parsed) == hashOf(module));
	CHECK(hashOf(loaded) == hashOf(module));
	CHECK(hashOf(canonical) == hashOf(module));
	CHECK(hashOf(optimized) != hashOf(module));
	CHECK(save(canonical) == image);

	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto options = withOption("engine.backend", backend);
			for (const auto* m : {&module, &parsed, &loaded, &optimized, &canonical}) {
				CHECK(c_api_check_ir_programs(options.get(), m->get()) == 0);
			}
		}
	}
}

TEST_CASE("C API: a recorded module at the SSA level", "[c-api][ir]") {
	const Module recorded(nautilus_module_create());
	REQUIRE(nautilus_module_set_name(recorded.get(), str("recorded")) == NAUTILUS_OK);
	const auto f = addFunction(recorded, "sum", I64, {I64});
	const auto total = nautilus_build_variable(f, nautilus_build_int(f, I64, 0));
	const auto i =
	    nautilus_begin_for(f, nautilus_build_int(f, I64, 0), nautilus_build_param(f, 0), nautilus_build_int(f, I64, 1));
	nautilus_build_assign(f, total, nautilus_build_binary(f, NAUTILUS_OP_ADD, total, i));
	REQUIRE(nautilus_set_loop_attributes(f, NAUTILUS_LOOP_VECTORIZE | NAUTILUS_LOOP_NO_OVERLAP |
	                                            NAUTILUS_LOOP_UNROLL(65535)) == NAUTILUS_OK);
	nautilus_end_for(f);
	nautilus_build_return(f, total);
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);

	const IrModule module(nautilus_ir_from_module(recorded.get()));
	INFO(lastError());
	REQUIRE(module != nullptr);
	// what was said about the loop came through the conversion, with the block that the loop comes back to
	std::vector<NautilusLoopAttributes> said;
	for (const auto block : blocksOf(module, nautilus_ir_find_function(module.get(), str("sum")))) {
		if (const auto attributes = nautilus_ir_block_loop_attributes(module.get(), block)) {
			said.push_back(attributes);
		}
	}
	CHECK(said == std::vector<NautilusLoopAttributes> {NAUTILUS_LOOP_VECTORIZE | NAUTILUS_LOOP_NO_OVERLAP |
	                                                   NAUTILUS_LOOP_UNROLL(65535)});
	CHECK(text(nautilus_ir_module_name(module.get())) == "recorded");
	// the adapter that calls the function is one too
	const auto functions =
	    list<NautilusIrFunction>([&](auto* out, size_t n) { return nautilus_ir_functions(module.get(), out, n); });
	CHECK(functions.size() == 2);
	CHECK(find(module, "sum", NAUTILUS_IR_OP_CONDBR).revision != 0);
	const Engine engine(nautilus_engine_create(nullptr));
	const Executable executable(nautilus_ir_compile(engine.get(), module.get(), nullptr));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	NautilusScalar result;
	REQUIRE(call(executable, "sum", {nautilus_scalar_i64(10)}, result) == NAUTILUS_OK);
	CHECK(result.as.i64 == 45);
}

TEST_CASE("C API: a finished module can be read", "[c-api][ir]") {
	const auto module = buildPrograms();
	auto* m = module.get();
	const auto functions =
	    list<NautilusIrFunction>([&](auto* out, size_t n) { return nautilus_ir_functions(m, out, n); });
	REQUIRE(functions.size() == 4);
	CHECK(text(nautilus_ir_function_name(m, functions[0])) == "magnitude");
	CHECK(nautilus_ir_function_linkage(m, functions[0]) == NAUTILUS_LINKAGE_INTERNAL);
	const auto gcd = nautilus_ir_find_function(m, str("gcd"));
	CHECK(same(gcd, functions[1]));
	CHECK(nautilus_ir_function_linkage(m, gcd) == NAUTILUS_LINKAGE_EXPORTED);
	CHECK(nautilus_ir_function_attributes(m, gcd) == NAUTILUS_IR_ATTR_NO_UNWIND);
	CHECK(nautilus_ir_function_result(m, gcd) == I64);
	CHECK(list<NautilusType>([&](auto* out, size_t n) { return nautilus_ir_function_params(m, gcd, out, n); }) ==
	      std::vector<NautilusType> {I64, I64});
	CHECK(nautilus_ir_find_function(m, str("lcm")).revision == 0);

	// entry, header, body and done; the block that nothing jumps to is gone
	const auto blocks = blocksOf(module, gcd);
	REQUIRE(blocks.size() == 4);
	// what was said about the loop is with its header, which was made last and is the second block
	CHECK(nautilus_ir_block_loop_attributes(m, blocks[0]) == NAUTILUS_LOOP_NONE);
	CHECK(nautilus_ir_block_loop_attributes(m, blocks[1]) == (NAUTILUS_LOOP_NO_VECTORIZE | NAUTILUS_LOOP_UNROLL(2)));
	CHECK(nautilus_ir_block_loop_attributes(m, blocks[2]) == NAUTILUS_LOOP_NONE);
	CHECK(print(module).find(" loop(novectorize, unroll 2):") != std::string::npos);
	const auto entry = instructionsOf(module, blocks[0]);
	REQUIRE(entry.size() == 5);
	CHECK(nautilus_ir_value_op(m, entry[0]) == NAUTILUS_IR_OP_BLOCKARG);
	CHECK(nautilus_ir_value_op(m, entry[2]) == NAUTILUS_IR_OP_CALL);
	CHECK(nautilus_ir_value_type(m, entry[2]) == I64);
	const auto arguments = operandsOf(module, entry[2]);
	REQUIRE(arguments.size() == 1);
	CHECK(same(arguments[0], entry[0]));
	CHECK(nautilus_ir_unwind_block(m, entry[2]).revision == 0);
	const auto callee = nautilus_ir_value_callee(m, entry[2]);
	CHECK(nautilus_ir_callee_kind(m, callee) == NAUTILUS_IR_CALLEE_INTERNAL);
	CHECK(text(nautilus_ir_callee_name(m, callee)) == "magnitude");
	CHECK(text(nautilus_ir_callee_module(m, callee)).empty());
	CHECK(same(nautilus_ir_callee_function(m, callee), functions[0]));
	CHECK(nautilus_ir_callee_attributes(m, callee) == NAUTILUS_IR_ATTR_NO_UNWIND);
	CHECK(nautilus_ir_callee_result(m, callee) == I64);
	CHECK(nautilus_ir_callee_params(m, callee, nullptr, 0) == 1);
	const auto header = successorsOf(module, entry[4]);
	REQUIRE(header.size() == 1);
	CHECK(same(header[0], blocks[1]));
	const auto start = argsOf(module, entry[4], 0);
	REQUIRE(start.size() == 2);
	CHECK(same(start[1], entry[3]));
	CHECK(operandsOf(module, entry[4]).empty());

	const auto test = instructionsOf(module, blocks[1]);
	REQUIRE(test.size() == 4);
	CHECK(nautilus_ir_value_op(m, test[2]) == NAUTILUS_IR_OP_CMP);
	CHECK(nautilus_ir_value_type(m, test[2]) == NAUTILUS_TYPE_BOOL);
	CHECK(nautilus_ir_value_flags(m, test[2]) == NAUTILUS_IR_CMP_EQ);
	const auto compared = operandsOf(module, test[2]);
	REQUIRE(compared.size() == 2);
	CHECK(same(compared[0], test[1]));
	CHECK(nautilus_ir_value_op(m, compared[1]) == NAUTILUS_IR_OP_CONSTANT);
	CHECK(nautilus_ir_value_type(m, compared[1]) == I64);
	CHECK(nautilus_ir_constant_bits(m, compared[1]) == 0);
	const auto branches = successorsOf(module, test[3]);
	REQUIRE(branches.size() == 2);
	CHECK(same(operandsOf(module, test[3]).at(0), test[2]));
	for (const auto block : branches) {
		const auto last = instructionsOf(module, block).back();
		const bool body = nautilus_ir_value_op(m, last) == NAUTILUS_IR_OP_BR;
		CHECK(same(block, branches[body ? 1 : 0]));
		if (body) {
			CHECK(same(successorsOf(module, last).at(0), blocks[1]));
			CHECK(same(argsOf(module, last, 0).at(0), test[1]));
		}
	}

	size_t size = 0;
	uint32_t align = 0;
	const auto* data = nautilus_ir_memory(m, find(module, "weighted", NAUTILUS_IR_OP_DATA_ADDR), &size, &align);
	REQUIRE(size == 32);
	CHECK(align == 8);
	int64_t weights[4];
	std::memcpy(weights, data, size);
	CHECK(weights[2] == 4);
	CHECK(nautilus_ir_memory(m, find(module, "weighted", NAUTILUS_IR_OP_ALLOCA), &size, nullptr) == nullptr);
	CHECK(size == 8);
	// a branch passes arguments to one of its targets only
	const auto limit = instructionsOf(module, blocksOf(module, functions[2]).at(0));
	CHECK(nautilus_ir_value_op(m, limit.back()) == NAUTILUS_IR_OP_BR);

	// what does not fit the instruction
	CHECK(nautilus_ir_constant_bits(m, entry[0]) == 0);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_ir_value_callee(m, entry[0]).revision == 0);
	CHECK(nautilus_ir_memory(m, entry[0], nullptr, nullptr) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_ir_successor_args(m, entry[4], 1, nullptr, 0) == 0);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_ir_blocks(m, gcd, nullptr, 1) == 0);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("C API: a handle belongs to one revision of a module", "[c-api][ir]") {
	const auto module = buildPrograms();
	const auto other = buildPrograms();
	const auto gcd = nautilus_ir_find_function(module.get(), str("gcd"));
	const auto value = find(module, "gcd", NAUTILUS_IR_OP_CALL);
	const auto block = blocksOf(module, gcd)[0];
	const auto callee = nautilus_ir_value_callee(module.get(), value);
	const auto isStale = [&](NautilusIrModuleRef m) {
		CHECK(nautilus_ir_function_name(m, gcd).length == 0);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_STALE_HANDLE);
		CHECK(nautilus_ir_value_op(m, value) == NAUTILUS_IR_OP_UNKNOWN);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_STALE_HANDLE);
		CHECK(nautilus_ir_instructions(m, block, nullptr, 0) == 0);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_STALE_HANDLE);
		CHECK(nautilus_ir_callee_name(m, callee).length == 0);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_STALE_HANDLE);
	};
	isStale(other.get());
	REQUIRE(nautilus_ir_optimize(module.get(), nullptr) == NAUTILUS_OK);
	isStale(module.get());
	const auto again = nautilus_ir_find_function(module.get(), str("gcd"));
	CHECK(text(nautilus_ir_function_name(module.get(), again)) == "gcd");
	REQUIRE(nautilus_ir_canonicalize(module.get()) == NAUTILUS_OK);
	CHECK(nautilus_ir_function_name(module.get(), again).length == 0);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_STALE_HANDLE);

	// a value of one function in another
	const auto status = finishWith([](NautilusIrModuleRef m, NautilusIrBuilderRef b) {
		const auto g = nautilus_ir_add_function(m, str("g"), I64, nullptr, 0, NAUTILUS_LINKAGE_EXPORTED, 0);
		nautilus_ir_build_ret(g, nautilus_ir_const_int(g, I64, 1));
		CHECK(nautilus_ir_build_ret(b, nautilus_ir_const_int(g, I64, 1)) == NAUTILUS_ERROR_STALE_HANDLE);
	});
	CHECK(status == NAUTILUS_ERROR_STALE_HANDLE);
}

TEST_CASE("C API: mistakes at the SSA level", "[c-api][ir]") {
	// found by the verifier
	CHECK(finishWith([](NautilusIrModuleRef, NautilusIrBuilderRef b) {
		      nautilus_ir_build_ret(
		          b, binary(b, NAUTILUS_IR_OP_ADD, param(b, 0), nautilus_ir_const_int(b, NAUTILUS_TYPE_I32, 1)));
	      }) == NAUTILUS_ERROR_VERIFICATION_FAILED);
	CHECK(diagnostic() == "NIR-V006");
	CHECK(lastError().find("'f'") != std::string::npos);
	CHECK(finishWith([](NautilusIrModuleRef, NautilusIrBuilderRef b) {
		      nautilus_ir_build_ret(b, NOTHING); // of a function with a result
	      }) == NAUTILUS_ERROR_VERIFICATION_FAILED);
	CHECK(diagnostic().substr(0, 5) == "NIR-V");
	CHECK(finishWith([](NautilusIrModuleRef, NautilusIrBuilderRef b) {
		      // the value is computed on one path only
		      const auto left = nautilus_ir_append_block(b, nullptr, 0), join = nautilus_ir_append_block(b, nullptr, 0);
		      const auto less = nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_LT, param(b, 0), param(b, 1));
		      nautilus_ir_build_cond_br(b, less, left, nullptr, 0, join, nullptr, 0);
		      nautilus_ir_position_at_end(b, left);
		      const auto sum = binary(b, NAUTILUS_IR_OP_ADD, param(b, 0), param(b, 1));
		      nautilus_ir_build_br(b, join, nullptr, 0);
		      nautilus_ir_position_at_end(b, join);
		      nautilus_ir_build_ret(b, sum);
	      }) == NAUTILUS_ERROR_VERIFICATION_FAILED);
	CHECK(diagnostic().substr(0, 5) == "NIR-V");
	CHECK(finishWith([](NautilusIrModuleRef, NautilusIrBuilderRef) {}) != NAUTILUS_OK); // no terminator

	// found while building
	const auto building = [](NautilusStatus status, auto&& build) {
		CHECK(finishWith([&](NautilusIrModuleRef m, NautilusIrBuilderRef b) {
			      build(m, b);
			      CHECK(nautilus_last_error_code() == status);
			      // the calls after the first failure do nothing
			      CHECK(nautilus_ir_const_int(b, I64, 1).revision == 0);
			      CHECK(nautilus_ir_build_ret(b, NOTHING) == status);
		      }) == status);
		CHECK(diagnostic().empty());
	};
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		const auto a = param(b, 0);
		nautilus_ir_build_op(b, NAUTILUS_IR_OP_ADD, 0, &a, 1);
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		const auto a = param(b, 0);
		nautilus_ir_build_op(b, NAUTILUS_IR_OP_BR, 0, &a, 1);
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_const_int(b, NAUTILUS_TYPE_I8, 128); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { param(b, 2); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		nautilus_ir_set_loop_attributes(b, nautilus_ir_entry_block(b),
		                                NAUTILUS_LOOP_VECTORIZE | NAUTILUS_LOOP_NO_VECTORIZE);
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT,
	         [](auto*, auto* b) { nautilus_ir_set_loop_attributes(b, nautilus_ir_entry_block(b), 1u << 3); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		nautilus_ir_set_loop_attributes(b, nautilus_ir_append_landing_pad(b), NAUTILUS_LOOP_NO_OVERLAP);
	});
	building(NAUTILUS_ERROR_STALE_HANDLE,
	         [](auto*, auto* b) { nautilus_ir_set_loop_attributes(b, NOWHERE, NAUTILUS_LOOP_NO_OVERLAP); });
	building(NAUTILUS_ERROR_STALE_HANDLE, [](auto*, auto* b) { binary(b, NAUTILUS_IR_OP_ADD, param(b, 0), NOTHING); });
	building(NAUTILUS_ERROR_INVALID_STATE, [](auto*, auto* b) {
		nautilus_ir_build_ret(b, param(b, 0));
		nautilus_ir_build_load(b, I64, param(b, 1));
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto* m, auto*) {
		const auto target = symbol(throwIfNegative);
		const NautilusType params[] = {I64};
		nautilus_ir_callee_native(m, &target, nullptr, I64, params, 1, 0); // no thunk
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto* m, auto* b) {
		const auto target = symbol(addOne);
		const NautilusType params[] = {I64};
		const auto callee = nautilus_ir_callee_native(m, &target, nullptr, I64, params, 1, NAUTILUS_IR_ATTR_NO_UNWIND);
		const auto a = param(b, 0);
		nautilus_ir_build_call(b, callee, &a, 1, nautilus_ir_append_landing_pad(b)); // nothing is thrown
	});

	// constants and operations that have a function of their own
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_const_float(b, I64, 1.0); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT,
	         [](auto*, auto* b) { nautilus_ir_const_float(b, NAUTILUS_TYPE_PTR, 0.0); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_const_int(b, NAUTILUS_TYPE_F64, 1); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_const_int(b, NAUTILUS_TYPE_U8, -1); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		nautilus_ir_build_cast(b, static_cast<NautilusIrCastKind>(NAUTILUS_IR_CAST_INTTOPTR + 1), param(b, 0), I64);
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT,
	         [](auto*, auto* b) { nautilus_ir_build_cast(b, static_cast<NautilusIrCastKind>(-1), param(b, 0), I64); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		// only a division and a remainder can throw
		nautilus_ir_build_checked_div(b, NAUTILUS_IR_OP_ADD, 0, param(b, 0), param(b, 1), NautilusIrBlock {});
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		// and a checked one is not made as a plain operation, which has no place for the exception
		const NautilusIrValue operands[] = {param(b, 0), param(b, 1)};
		nautilus_ir_build_op(b, NAUTILUS_IR_OP_DIV, NAUTILUS_IR_FLAG_CHECKED, operands, 2);
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT,
	         [](auto*, auto* b) { nautilus_ir_build_op(b, NAUTILUS_IR_OP_ADD, 0, nullptr, 2); });
	// data objects and bindings
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_data(b, "x", 0, 1); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_data(b, nullptr, 1, 1); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_data(b, "x", 1, 3); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_data(b, "x", 1, 8192); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_data(b, "x", 1, 0); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_binding(b, str(""), 8, 8); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) { nautilus_ir_build_binding(b, str("state"), 8, 6); });
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		nautilus_ir_build_binding(b, str("state"), 8, 8);
		nautilus_ir_build_binding(b, str("state"), 16, 8); // the same name with another size
	});
	building(NAUTILUS_ERROR_INVALID_ARGUMENT, [](auto*, auto* b) {
		nautilus_ir_build_binding(b, str("state"), 8, 8);
		nautilus_ir_build_binding(b, str("state"), 8, 16); // and with another alignment
	});

	// functions and names: a mistake stays with the module, as one in a function does
	const auto declaring = [](auto&& mistake) {
		const IrModule module(nautilus_ir_module_create());
		mistake(module);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
		CHECK(add(module, "f", I64, {}) == nullptr);
		CHECK(nautilus_ir_module_finish(module.get()) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	};
	declaring([](const IrModule& m) { CHECK(add(m, "", I64, {}) == nullptr); });
	declaring([](const IrModule& m) { CHECK(add(m, "f", I64, {}, 0, static_cast<NautilusLinkage>(7)) == nullptr); });
	declaring([](const IrModule& m) { CHECK(add(m, "f", I64, {NAUTILUS_TYPE_VOID}) == nullptr); });
	declaring([](const IrModule& m) {
		CHECK(nautilus_ir_module_set_name(m.get(), str("")) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	});
	CHECK(nautilus_ir_module_set_name(nullptr, str("m")) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	{
		const IrModule module(nautilus_ir_module_create());
		const auto b = add(module, "f", I64, {});
		REQUIRE(b != nullptr);
		nautilus_ir_build_ret(b, nautilus_ir_const_int(b, I64, 3));
		CHECK(nautilus_ir_module_set_name(module.get(), str("named")) == NAUTILUS_OK);
		CHECK(nautilus_ir_module_finish(module.get()) == NAUTILUS_OK);
		CHECK(text(nautilus_ir_module_name(module.get())) == "named");
	}

	// the life of a module
	const IrModule empty(nautilus_ir_module_create());
	CHECK(nautilus_ir_functions(empty.get(), nullptr, 0) == 0);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_STATE);
	CHECK(nautilus_ir_module_finish(empty.get()) == NAUTILUS_ERROR_INVALID_STATE);
	const auto module = buildPrograms();
	CHECK(nautilus_ir_module_finish(module.get()) == NAUTILUS_ERROR_INVALID_STATE);
	CHECK(add(module, "late", I64, {}) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_STATE);
	CHECK(nautilus_ir_print(module.get(), nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_ir_optimize(nullptr, nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_ir_parse(str("module {")) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(diagnostic().substr(0, 5) == "NIR-P");
	CHECK(nautilus_ir_load("text", 4) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_IMAGE);
	CHECK(diagnostic().substr(0, 5) == "NIR-L");
}

namespace {
int64_t hostCounter = 0;
}

// The constants of a bool, and the address of host memory by its address and of a null pointer.
TEST_CASE("C API: bool constants and host pointers at the SSA level", "[c-api][ir]") {
	const IrModule module(nautilus_ir_module_create());
	{
		// (x < y ? true : false) == true ? *&hostCounter + (null == null) : -1
		const auto b = add(module, "f", I64, {I64, I64});
		const auto less = nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_LT, param(b, 0), param(b, 1));
		const NautilusIrValue picked[] = {less, nautilus_ir_const_bool(b, true), nautilus_ir_const_bool(b, false)};
		const auto flag = nautilus_ir_build_op(b, NAUTILUS_IR_OP_SELECT, 0, picked, 3);
		const auto counter = nautilus_ir_build_pointer(b, nautilus_ir_address(&hostCounter));
		const auto null = nautilus_ir_build_pointer(b, nautilus_ir_address(nullptr));
		const auto isNull = nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_EQ, null, nautilus_ir_build_pointer(b, {}));
		const auto loaded = nautilus_ir_build_load(b, I64, counter);
		const auto sum =
		    binary(b, NAUTILUS_IR_OP_ADD, loaded, nautilus_ir_build_cast(b, NAUTILUS_IR_CAST_ZEXT, isNull, I64));
		const NautilusIrValue result[] = {flag, sum, nautilus_ir_const_int(b, I64, -1)};
		nautilus_ir_build_ret(b, nautilus_ir_build_op(b, NAUTILUS_IR_OP_SELECT, 0, result, 3));
	}
	INFO(lastError());
	REQUIRE(nautilus_ir_module_finish(module.get()) == NAUTILUS_OK);
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			const Executable executable(nautilus_ir_compile(engine.get(), module.get(), nullptr));
			INFO(lastError());
			REQUIRE(executable != nullptr);
			NautilusScalar result;
			hostCounter = 41;
			REQUIRE(call(executable, "f", {nautilus_scalar_i64(1), nautilus_scalar_i64(2)}, result) == NAUTILUS_OK);
			CHECK(result.as.i64 == 42);
			hostCounter = std::numeric_limits<int64_t>::max() - 1; // the memory is read by every call
			REQUIRE(call(executable, "f", {nautilus_scalar_i64(-5), nautilus_scalar_i64(-4)}, result) == NAUTILUS_OK);
			CHECK(result.as.i64 == std::numeric_limits<int64_t>::max());
			REQUIRE(call(executable, "f", {nautilus_scalar_i64(2), nautilus_scalar_i64(2)}, result) == NAUTILUS_OK);
			CHECK(result.as.i64 == -1);
		}
	}
}

TEST_CASE("C API: calls and exceptions at the SSA level", "[c-api][ir]") {
	const IrModule module(nautilus_ir_module_create());
	const auto b = add(module, "f", I64, {I64, I64});
	const std::vector<NautilusType> unary {I64};
	const auto throwing = symbol(throwIfNegative), one = symbol(addOne), clean = symbol(cleanup);
	const auto thrower = nautilus_ir_callee_native(module.get(), &throwing, &throwThunk, I64, unary.data(), 1, 0);
	const auto plain =
	    nautilus_ir_callee_native(module.get(), &one, nullptr, I64, unary.data(), 1, NAUTILUS_IR_ATTR_NO_UNWIND);
	const auto cleaner = nautilus_ir_callee_native(module.get(), &clean, nullptr, NAUTILUS_TYPE_VOID, nullptr, 0,
	                                               NAUTILUS_IR_ATTR_NO_UNWIND);
	const auto indirect = nautilus_ir_callee_native(module.get(), nullptr, &throwThunk, I64, unary.data(), 1, 0);
	const auto intrinsic = nautilus_ir_callee_intrinsic(module.get(), str("captest.ir_add_one"));

	const auto pad = nautilus_ir_append_landing_pad(b);
	const auto outerPad = nautilus_ir_append_landing_pad(b);
	auto x = param(b, 0);
	x = nautilus_ir_build_call(b, thrower, &x, 1, pad);   // + 2
	x = nautilus_ir_build_call(b, plain, &x, 1, NOWHERE); // + 1
	x = nautilus_ir_build_call_indirect(b, indirect, nautilus_ir_build_function_address(b, thrower), &x, 1,
	                                    outerPad);            // + 2
	x = nautilus_ir_build_call(b, intrinsic, &x, 1, NOWHERE); // + 1
	x = nautilus_ir_build_checked_div(b, NAUTILUS_IR_OP_DIV, 0, x, param(b, 1), outerPad);
	x = nautilus_ir_build_call(b, thrower, &x, 1, NOWHERE); // + 2, or it leaves the function
	nautilus_ir_build_ret(b, x);
	nautilus_ir_position_at_end(b, pad);
	nautilus_ir_build_call(b, cleaner, nullptr, 0, NOWHERE);
	nautilus_ir_build_br(b, outerPad, nullptr, 0);
	nautilus_ir_position_at_end(b, outerPad);
	nautilus_ir_build_call(b, cleaner, nullptr, 0, NOWHERE);
	nautilus_ir_build_resume(b);
	const auto status = nautilus_ir_module_finish(module.get());
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);

	const auto blocks = blocksOf(module, nautilus_ir_find_function(module.get(), str("f")));
	REQUIRE(blocks.size() == 3);
	CHECK_FALSE(nautilus_ir_block_is_landing_pad(module.get(), blocks[0]));
	CHECK(nautilus_ir_block_is_landing_pad(module.get(), blocks[1]));
	CHECK(nautilus_ir_block_is_landing_pad(module.get(), blocks[2]));
	const auto first = find(module, "f", NAUTILUS_IR_OP_CALL);
	CHECK(same(nautilus_ir_unwind_block(module.get(), first), blocks[1]));
	CHECK(same(nautilus_ir_unwind_block(module.get(), find(module, "f", NAUTILUS_IR_OP_DIV)), blocks[2]));
	const auto target = nautilus_ir_value_callee(module.get(), first);
	CHECK(nautilus_ir_callee_kind(module.get(), target) == NAUTILUS_IR_CALLEE_NATIVE);
	CHECK(nautilus_ir_callee_name(module.get(), target).length == 0);
	const auto called = find(module, "f", NAUTILUS_IR_OP_CALL_INDIRECT);
	CHECK(operandsOf(module, called).size() == 2);
	std::vector<std::string> names;
	for (const auto value : instructionsOf(module, blocks[0])) {
		if (nautilus_ir_value_op(module.get(), value) == NAUTILUS_IR_OP_CALL) {
			names.push_back(text(nautilus_ir_callee_name(module.get(), nautilus_ir_value_callee(module.get(), value))));
		}
	}
	CHECK(std::count(names.begin(), names.end(), "captest.ir_add_one") == 1);

	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			const Executable executable(nautilus_ir_compile(engine.get(), module.get(), nullptr));
			INFO(lastError());
			REQUIRE(executable != nullptr);
			NautilusScalar result;
			const auto run = [&](int64_t a, int64_t divisor) {
				cleanups = 0;
				return call(executable, "f", {nautilus_scalar_i64(a), nautilus_scalar_i64(divisor)}, result);
			};
			CHECK(run(4, 2) == NAUTILUS_OK);
			CHECK(result.as.i64 == 7);
			CHECK(cleanups == 0);
			CHECK(run(-1, 2) == NAUTILUS_ERROR_EXCEPTION); // of the first call: both landing pads
			CHECK(lastError().find("thrown by C++") != std::string::npos);
			CHECK(cleanups == 2);
			CHECK(run(4, 0) == NAUTILUS_ERROR_EXCEPTION); // of the division
			CHECK(cleanups == 1);
			CHECK(run(4, -2) == NAUTILUS_ERROR_EXCEPTION); // of the last call
			CHECK(cleanups == 0);
		}
	}
}

TEST_CASE("C API: extension operations at the SSA level", "[c-api][ir]") {
	const IrModule built(nautilus_ir_module_create());
	const auto b = add(built, "f", I64, {I64, I64});
	const NautilusIrValue operands[] = {param(b, 0), param(b, 1), param(b, 0)};
	const auto sum = nautilus_ir_build_extension(b, str("captest.sum_all@1"), I64, 0, operands, 3);
	nautilus_ir_build_ret(b, sum);
	const auto status = nautilus_ir_module_finish(built.get());
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);
	const auto op = find(built, "f", NAUTILUS_IR_OP_EXTENSION);
	CHECK(text(nautilus_ir_symbol_name(built.get(), op)) == "captest.sum_all");
	CHECK(nautilus_ir_value_type(built.get(), op) == I64);
	CHECK(operandsOf(built, op).size() == 3);
	CHECK(finishWith([&](NautilusIrModuleRef, NautilusIrBuilderRef f) {
		      nautilus_ir_build_extension(f, str("captest.unknown"), I64, 0, nullptr, 0);
	      }) != NAUTILUS_OK);

	const IrModule parsed(nautilus_ir_parse(str("nir 1.0\n"
	                                            "func export @g : (i64) -> i64 {\n"
	                                            "^b0(%0: i64):\n"
	                                            "  %1 = captest.make_pair %0, 1:i64 : !captest.pair\n"
	                                            "  ret %0\n"
	                                            "}\n")));
	INFO(lastError());
	REQUIRE(parsed != nullptr);
	const auto pair = find(parsed, "g", NAUTILUS_IR_OP_EXTENSION);
	CHECK(text(nautilus_ir_symbol_name(parsed.get(), pair)) == "captest.make_pair");
	CHECK(nautilus_ir_value_type(parsed.get(), pair) == nautilus_ir_extension_type(str("captest.pair")));
}

TEST_CASE("C API: values of a type of a plugin", "[c-api][ir]") {
	const auto pair = nautilus_ir_extension_type(str("captest.pair"));
	REQUIRE(pair > NAUTILUS_TYPE_EXTENSION);
	CHECK(nautilus_ir_extension_type(str("captest.pair@1")) == pair);
	CHECK(text(nautilus_ir_type_name(pair)) == "captest.pair");
	uint32_t align = 0;
	CHECK(nautilus_ir_type_size(pair, &align) == 16);
	CHECK(align == 16);
	CHECK(text(nautilus_ir_type_name(NAUTILUS_TYPE_U16)) == "u16");
	CHECK(nautilus_ir_type_size(NAUTILUS_TYPE_U16, nullptr) == 2);
	CHECK(nautilus_ir_type_size(NAUTILUS_TYPE_VOID, nullptr) == 0);
	CHECK(nautilus_ir_type_name(NAUTILUS_TYPE_EXTENSION).length == 0);
	CHECK(nautilus_ir_type_size(NAUTILUS_TYPE_EXTENSION + 255, nullptr) == 0);
	for (const auto* unknown : {"captest.triple", "captest.pair@2"}) {
		CHECK(nautilus_ir_extension_type(str(unknown)) == NAUTILUS_TYPE_VOID);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_NOT_FOUND);
	}

	// pair shift(pair v) { return v + {10, -20}; }
	// int64_t f(pair* p, int64_t x) { pair v = shift(x < 0 ? *p : pair {x, 1}); *p = v; return sum_all(sum(v), x, 0); }
	const IrModule module(nautilus_ir_module_create());
	const int64_t amount[] = {10, -20};
	const auto shift = add(module, "shift", pair, {pair}, NAUTILUS_IR_ATTR_NO_UNWIND, NAUTILUS_LINKAGE_INTERNAL);
	const NautilusIrValue sides[] = {param(shift, 0), nautilus_ir_const_bytes(shift, pair, amount, sizeof(amount))};
	nautilus_ir_build_ret(shift, nautilus_ir_build_extension(shift, str("captest.add_pair"), pair, 0, sides, 2));
	const auto f = add(module, "f", I64, {PTR, I64});
	const auto made = nautilus_ir_append_block(f, nullptr, 0), done = nautilus_ir_append_block(f, &pair, 1);
	const auto p = param(f, 0), x = param(f, 1), zero = nautilus_ir_const_int(f, I64, 0);
	const auto loaded = nautilus_ir_build_load(f, pair, p);
	nautilus_ir_build_cond_br(f, nautilus_ir_build_compare(f, NAUTILUS_IR_CMP_LT, x, zero), done, &loaded, 1, made,
	                          nullptr, 0);
	nautilus_ir_position_at_end(f, made);
	const NautilusIrValue parts[] = {x, nautilus_ir_const_int(f, I64, 1)};
	const auto value = nautilus_ir_build_extension(f, str("captest.make_pair"), pair, 0, parts, 2);
	nautilus_ir_build_br(f, done, &value, 1);
	nautilus_ir_position_at_end(f, done);
	const auto argument = nautilus_ir_block_param(f, done, 0);
	const auto shifted =
	    nautilus_ir_build_call(f, nautilus_ir_callee_internal(module.get(), shift), &argument, 1, NOWHERE);
	const NautilusIrValue store[] = {p, shifted};
	nautilus_ir_build_op(f, NAUTILUS_IR_OP_STORE, 0, store, 2);
	const NautilusIrValue all[] = {nautilus_ir_build_extension(f, str("captest.sum_pair"), I64, 0, &shifted, 1), x,
	                               zero};
	nautilus_ir_build_ret(f, nautilus_ir_build_extension(f, str("captest.sum_all"), I64, 0, all, 3));
	const auto status = nautilus_ir_module_finish(module.get());
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);

	const auto original = print(module);
	CHECK(original.find("!captest.pair") != std::string::npos);
	const IrModule parsed(nautilus_ir_parse(str(original.c_str())));
	REQUIRE(parsed != nullptr);
	CHECK(print(parsed) == original);
	const auto image = save(module);
	const IrModule reread(nautilus_ir_load(image.data(), image.size()));
	INFO(lastError());
	REQUIRE(reread != nullptr);
	CHECK(hashOf(reread) == hashOf(module));
	for (const auto* m : {&module, &parsed, &reread}) {
		const auto g = nautilus_ir_find_function(m->get(), str("shift"));
		CHECK(nautilus_ir_function_result(m->get(), g) == pair);
		CHECK(list<NautilusType>([&](auto* out, size_t n) {
			      return nautilus_ir_function_params(m->get(), g, out, n);
		      }) == std::vector<NautilusType> {pair});
		const auto constant = operandsOf(*m, find(*m, "shift", NAUTILUS_IR_OP_EXTENSION)).at(1);
		CHECK(nautilus_ir_value_type(m->get(), constant) == pair);
		int64_t bytes[2] = {0, 0};
		CHECK(nautilus_ir_constant_bytes(m->get(), constant, bytes, sizeof(bytes)) == 16);
		CHECK(bytes[0] == 10);
		CHECK(bytes[1] == -20);
		CHECK(nautilus_ir_constant_bytes(m->get(), constant, nullptr, 0) == 16);
		CHECK(nautilus_ir_constant_bits(m->get(), constant) == 0);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_TYPE_MISMATCH);
		int64_t one = 0;
		const auto scalar = operandsOf(*m, find(*m, "f", NAUTILUS_IR_OP_EXTENSION)).at(1);
		CHECK(nautilus_ir_constant_bytes(m->get(), scalar, &one, sizeof(one)) == 8);
		CHECK(one == 1);
	}

	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			for (const auto* m : {&module, &reread}) {
				const Executable executable(nautilus_ir_compile(engine.get(), m->get(), nullptr));
				INFO(lastError());
				REQUIRE(executable != nullptr);
				alignas(16) int64_t memory[2] = {100, 200};
				NautilusScalar pointer {}, result;
				pointer.type = PTR;
				pointer.as.ptr = memory;
				CHECK(call(executable, "f", {pointer, nautilus_scalar_i64(-1)}, result) == NAUTILUS_OK);
				CHECK(result.as.i64 == 289);
				CHECK(memory[0] == 110);
				CHECK(memory[1] == 180);
				CHECK(call(executable, "f", {pointer, nautilus_scalar_i64(5)}, result) == NAUTILUS_OK);
				CHECK(result.as.i64 == 1);
				CHECK(memory[0] == 15);
				CHECK(memory[1] == -19);
			}
		}
	}
}

TEST_CASE("C API: mistakes with a type of a plugin", "[c-api][ir]") {
	const auto pair = nautilus_ir_extension_type(str("captest.pair"));
	const int64_t bytes[] = {1, 2};
	CHECK(finishWith([&](NautilusIrModuleRef, NautilusIrBuilderRef b) {
		      nautilus_ir_const_bytes(b, pair, bytes, 8);
	      }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(finishWith([&](NautilusIrModuleRef, NautilusIrBuilderRef b) { nautilus_ir_const_bytes(b, I64, bytes, 8); }) ==
	      NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(finishWith([&](NautilusIrModuleRef, NautilusIrBuilderRef b) {
		      nautilus_ir_build_load(b, NAUTILUS_TYPE_EXTENSION, param(b, 0));
	      }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	// arithmetic is for the operations of the plugin
	CHECK(finishWith([&](NautilusIrModuleRef, NautilusIrBuilderRef b) {
		      const auto value = nautilus_ir_const_bytes(b, pair, bytes, sizeof(bytes));
		      binary(b, NAUTILUS_IR_OP_ADD, value, value);
		      nautilus_ir_build_ret(b, param(b, 0));
	      }) == NAUTILUS_ERROR_VERIFICATION_FAILED);
	// an exported function has the calling convention of C, which the pair names no type for
	const IrModule module(nautilus_ir_module_create());
	const auto f = add(module, "f", pair, {pair});
	nautilus_ir_build_ret(f, param(f, 0));
	CHECK(nautilus_ir_module_finish(module.get()) == NAUTILUS_ERROR_VERIFICATION_FAILED);
	CHECK(diagnostic() == "NIR-V035");
	// the structured builder has the types of the core only
	const Module structured(nautilus_module_create());
	CHECK(addFunction(structured, "f", I64, {pair}) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);

	// a module that only copies them has no operation of the plugin
	const IrModule copying(nautilus_ir_module_create());
	const auto copy = add(copying, "copy", NAUTILUS_TYPE_VOID, {PTR, PTR});
	const NautilusIrValue store[] = {param(copy, 1), nautilus_ir_build_load(copy, pair, param(copy, 0))};
	nautilus_ir_build_op(copy, NAUTILUS_IR_OP_STORE, 0, store, 2);
	nautilus_ir_build_ret(copy, NOTHING);
	REQUIRE(nautilus_ir_module_finish(copying.get()) == NAUTILUS_OK);
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			const Executable executable(nautilus_ir_compile(engine.get(), copying.get(), nullptr));
			INFO(lastError());
			REQUIRE(executable != nullptr);
			alignas(16) int64_t from[2] = {3, 4}, to[2] = {0, 0};
			NautilusScalar source {}, target {}, result;
			source.type = target.type = PTR;
			source.as.ptr = from;
			target.as.ptr = to;
			CHECK(call(executable, "copy", {source, target}, result) == NAUTILUS_OK);
			CHECK(to[0] == 3);
			CHECK(to[1] == 4);
		}
	}
}

// A value of a plugin's type without a C ABI cannot be handed to code that the module does not contain: a native
// function, a function behind a pointer, or whoever gets the address of a function that takes one.
TEST_CASE("C API: a value of a type of a plugin does not leave the module by value", "[c-api][ir]") {
	const auto pair = nautilus_ir_extension_type(str("captest.pair"));
	struct Case {
		const char* name;
		std::function<void(const IrModule&)> build;
	};
	const std::vector<Case> cases = {
	    {"a native function",
	     [&](const IrModule& m) {
		     const auto target = symbol(sumPair);
		     const auto callee =
		         nautilus_ir_callee_native(m.get(), &target, nullptr, I64, &pair, 1, NAUTILUS_IR_ATTR_NO_UNWIND);
		     const auto b = add(m, "f", I64, {PTR});
		     const auto value = nautilus_ir_build_load(b, pair, param(b, 0));
		     nautilus_ir_build_ret(b, nautilus_ir_build_call(b, callee, &value, 1, NautilusIrBlock {}));
	     }},
	    {"an indirect call",
	     [&](const IrModule& m) {
		     const auto callee =
		         nautilus_ir_callee_native(m.get(), nullptr, nullptr, I64, &pair, 1, NAUTILUS_IR_ATTR_NO_UNWIND);
		     const auto b = add(m, "f", I64, {PTR, PTR});
		     const auto value = nautilus_ir_build_load(b, pair, param(b, 0));
		     nautilus_ir_build_ret(
		         b, nautilus_ir_build_call_indirect(b, callee, param(b, 1), &value, 1, NautilusIrBlock {}));
	     }},
	    {"the address of a function",
	     [&](const IrModule& m) {
		     const auto inner = add(m, "inner", pair, {pair}, NAUTILUS_IR_ATTR_NO_UNWIND, NAUTILUS_LINKAGE_INTERNAL);
		     nautilus_ir_build_ret(inner, param(inner, 0));
		     const auto b = add(m, "f", PTR, {});
		     nautilus_ir_build_ret(b,
		                           nautilus_ir_build_function_address(b, nautilus_ir_callee_internal(m.get(), inner)));
	     }},
	};
	for (const auto& c : cases) {
		CAPTURE(c.name);
		const IrModule module(nautilus_ir_module_create());
		c.build(module);
		// the verifier stops it, so no backend has to refuse it while lowering
		CHECK(nautilus_ir_module_finish(module.get()) == NAUTILUS_ERROR_VERIFICATION_FAILED);
		CHECK(diagnostic() == "NIR-V035");
		CHECK(lastError().find("a type without a C ABI") != std::string::npos);
		const Engine engine(nautilus_engine_create(nullptr));
		CHECK(nautilus_ir_compile(engine.get(), module.get(), nullptr) == nullptr);
	}
}

TEST_CASE("C API: names, bindings and other modules at the SSA level", "[c-api][ir]") {
	int64_t factor = 5;
	const Options options(nautilus_options_create());
	REQUIRE(nautilus_options_set_binding(options.get(), str("factor"), &factor, 8, 8) == NAUTILUS_OK);
	REQUIRE(nautilus_options_set_resolver(options.get(), findAddOne, nullptr) == NAUTILUS_OK);
	const std::vector<NautilusType> unary {I64}, adapter {PTR, PTR};

	const IrModule library(nautilus_ir_module_create());
	REQUIRE(nautilus_ir_module_set_name(library.get(), str("library")) == NAUTILUS_OK);
	const auto scale = add(library, "scale", I64, unary, NAUTILUS_IR_ATTR_NO_UNWIND);
	const auto one = symbol(addOne);
	const auto increment =
	    nautilus_ir_callee_native(library.get(), &one, nullptr, I64, unary.data(), 1, NAUTILUS_IR_ATTR_NO_UNWIND);
	const auto x = param(scale, 0);
	const auto loaded = nautilus_ir_build_load(scale, I64, nautilus_ir_build_binding(scale, str("factor"), 8, 8));
	nautilus_ir_build_ret(
	    scale, binary(scale, NAUTILUS_IR_OP_MUL, nautilus_ir_build_call(scale, increment, &x, 1, NOWHERE), loaded));
	const auto divide = add(library, "divide", I64, unary);
	nautilus_ir_build_ret(divide, nautilus_ir_build_checked_div(divide, NAUTILUS_IR_OP_DIV, 0,
	                                                            nautilus_ir_const_int(divide, I64, 60),
	                                                            param(divide, 0), NOWHERE));
	REQUIRE(nautilus_ir_module_finish(library.get()) == NAUTILUS_OK);
	size_t size = 0;
	const auto binding = find(library, "scale", NAUTILUS_IR_OP_BIND_ADDR);
	CHECK(text(nautilus_ir_symbol_name(library.get(), binding)) == "factor");
	CHECK(nautilus_ir_memory(library.get(), binding, &size, nullptr) == nullptr);
	CHECK(size == 8);

	// the image has the name, the module still the address
	const auto image = save(library, nameAddOne);
	const IrModule reread(nautilus_ir_load(image.data(), image.size()));
	REQUIRE(reread != nullptr);
	const auto calleeName = [](const IrModule& m) {
		return text(
		    nautilus_ir_callee_name(m.get(), nautilus_ir_value_callee(m.get(), find(m, "scale", NAUTILUS_IR_OP_CALL))));
	};
	CHECK(calleeName(reread) == "addOne");
	CHECK(calleeName(library).empty());

	const IrModule user(nautilus_ir_module_create());
	const auto f = add(user, "f", I64, unary);
	const auto imported = nautilus_ir_callee_imported(user.get(), str("library"), str("scale"), I64, unary.data(), 1,
	                                                  NAUTILUS_IR_ATTR_NO_UNWIND);
	const auto dividing = nautilus_ir_callee_imported(user.get(), str("library"), str("divide$call"),
	                                                  NAUTILUS_TYPE_VOID, adapter.data(), 2, 0);
	const auto argument = nautilus_ir_build_alloca(f, sizeof(NautilusScalar), alignof(NautilusScalar));
	const auto quotient = nautilus_ir_build_alloca(f, 8, 8);
	const auto a = param(f, 0);
	const NautilusIrValue store[] = {
	    binary(f, NAUTILUS_IR_OP_ADD, argument,
	           nautilus_ir_const_int(f, I64, static_cast<int64_t>(offsetof(NautilusScalar, as)))),
	    a};
	nautilus_ir_build_op(f, NAUTILUS_IR_OP_STORE, 0, store, 2);
	const NautilusIrValue places[] = {argument, quotient};
	nautilus_ir_build_call(f, dividing, places, 2, NOWHERE);
	nautilus_ir_build_ret(f, binary(f, NAUTILUS_IR_OP_ADD, nautilus_ir_build_call(f, imported, &a, 1, NOWHERE),
	                                nautilus_ir_build_load(f, I64, quotient)));
	const auto status = nautilus_ir_module_finish(user.get());
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);
	const auto call0 = find(user, "f", NAUTILUS_IR_OP_CALL);
	CHECK(text(nautilus_ir_callee_module(user.get(), nautilus_ir_value_callee(user.get(), call0))) == "library");
	NautilusBytes bytes {};
	CHECK(nautilus_ir_save(user.get(), nullptr, nullptr, &bytes) == NAUTILUS_ERROR_UNAVAILABLE);

	// a function that may throw, imported by its own name
	const IrModule wrong(nautilus_ir_module_create());
	const auto g = add(wrong, "g", I64, unary);
	const auto direct =
	    nautilus_ir_callee_imported(wrong.get(), str("library"), str("divide"), I64, unary.data(), 1, 0);
	const auto y = param(g, 0);
	nautilus_ir_build_ret(g, nautilus_ir_build_call(g, direct, &y, 1, NOWHERE));
	REQUIRE(nautilus_ir_module_finish(wrong.get()) == NAUTILUS_OK);

	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			CHECK(nautilus_ir_compile(engine.get(), user.get(), options.get()) == nullptr); // no library yet
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			CHECK(nautilus_ir_compile(engine.get(), reread.get(), nullptr) == nullptr); // nothing to find names with
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			const Executable exporter(nautilus_ir_compile(engine.get(), reread.get(), options.get()));
			INFO(lastError());
			REQUIRE(exporter != nullptr);
			CHECK(nautilus_ir_compile(engine.get(), wrong.get(), nullptr) == nullptr);
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			CHECK(lastError().find("divide$call") != std::string::npos);
			const Executable importer(nautilus_ir_compile(engine.get(), user.get(), options.get()));
			INFO(lastError());
			REQUIRE(importer != nullptr);
			NautilusScalar result;
			CHECK(call(importer, "f", {nautilus_scalar_i64(3)}, result) == NAUTILUS_OK);
			CHECK(result.as.i64 == 40);
			CHECK(call(importer, "f", {nautilus_scalar_i64(0)}, result) == NAUTILUS_ERROR_EXCEPTION);

			// the executable saves what the library is needed for as well
			REQUIRE(nautilus_executable_save(importer.get(), nameAddOne, nullptr, &bytes) == NAUTILUS_OK);
			const Engine fresh(nautilus_engine_create(nullptr));
			const Executable alone(nautilus_engine_load(fresh.get(), bytes.data, bytes.length, options.get()));
			nautilus_bytes_dispose(bytes);
			INFO(lastError());
			REQUIRE(alone != nullptr);
			CHECK(call(alone, "f", {nautilus_scalar_i64(3)}, result) == NAUTILUS_OK);
			CHECK(result.as.i64 == 40);
		}
	}
}

} // namespace nautilus::capi::test
