#include "nautilus/JITCompiler.hpp"
#include "nautilus/api/c/CallAdapters.hpp"
#include "nautilus/api/c/EngineInternal.hpp"
#include "nautilus/c/ir.h"
#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/Hash.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/Passes.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <deque>
#include <stdexcept>

using namespace nautilus::capi;
namespace nir = nautilus::nir;
namespace passes = nautilus::passes;
namespace ext = nautilus::ext;
using nir::NONE;
using nir::Op;
using nir::TypeId;

/// A function that is being built. The values of its handles are the uids of the instructions in `code`, the blocks
/// their index in it.
struct NautilusOpaqueIrBuilder {
	NautilusIrModuleRef module;
	uint32_t index;
	/// Of the handles of its blocks and values.
	uint32_t revision;
	passes::MutableFunction code;
	std::vector<TypeId> types; // by uid
	uint32_t current = 0;
};

struct NautilusOpaqueIrModule {
	/// What a call names while the module is built: the callee, or the signature of an indirect call, and its thunk.
	struct Callee {
		uint32_t callee; // NONE for an indirect call
		uint32_t signature;
		uint32_t attributes;
		uint32_t thunk;
	};
	/// The instructions and blocks of a function in the sections of the module.
	struct Range {
		uint32_t firstInst, firstBlock, function;
	};

	std::shared_ptr<const nir::Module> nir;
	/// Of the handles; those of the values and blocks of an unfinished function are the builder's.
	uint32_t revision;
	std::vector<Range> ranges; // in the order of their instructions, once the module is finished

	// while it is built
	std::shared_ptr<nir::Module> building;
	std::deque<NautilusOpaqueIrBuilder> builders;
	std::vector<Callee> callees;
	/// The first failure of a call that builds, or of the verifier.
	NautilusStatus status = NAUTILUS_OK;
	std::string message, diagnostic;
};

// The enumerations of the header are the numbers of NIR.
#define SAME_OP(upper, name) static_assert(NAUTILUS_IR_OP_##upper == static_cast<int>(Op::name))
SAME_OP(ADD, Add);
SAME_OP(SUB, Sub);
SAME_OP(MUL, Mul);
SAME_OP(DIV, Div);
SAME_OP(REM, Rem);
SAME_OP(FNEG, FNeg);
SAME_OP(AND, And);
SAME_OP(OR, Or);
SAME_OP(NOT, Not);
SAME_OP(BAND, BAnd);
SAME_OP(BOR, BOr);
SAME_OP(BXOR, BXor);
SAME_OP(BNOT, BNot);
SAME_OP(SHL, Shl);
SAME_OP(SHR, Shr);
SAME_OP(CMP, Cmp);
SAME_OP(SELECT, Select);
SAME_OP(CAST, Cast);
SAME_OP(LOAD, Load);
SAME_OP(STORE, Store);
SAME_OP(ALLOCA, Alloca);
SAME_OP(CALL, Call);
SAME_OP(CALL_INDIRECT, CallIndirect);
SAME_OP(FUNCADDR, FuncAddr);
SAME_OP(BIND_ADDR, BindAddr);
SAME_OP(DATA_ADDR, DataAddr);
SAME_OP(PTR_CONST, PtrConst);
SAME_OP(BLOCKARG, BlockArg);
SAME_OP(BR, Br);
SAME_OP(CONDBR, CondBr);
SAME_OP(RET, Ret);
SAME_OP(RESUME, Resume);
#undef SAME_OP
#define NIR_OP(Name, code, text, a, b, c, flags) +(((flags) & (nir::OpPreSSAOnly)) == 0)
namespace nautilus::nir {
static_assert(0
#include "nautilus/nir/Opcodes.def"
                  == 32,
              "an operation was added to NIR: add it to nautilus/c/ir.h and above");
} // namespace nautilus::nir
#undef NIR_OP
static_assert(NAUTILUS_IR_OP_EXTENSION == nir::FIRST_EXTENSION_OP);
static_assert(NAUTILUS_IR_CAST_SEXT == static_cast<int>(nir::CastKind::Sext));
static_assert(NAUTILUS_IR_CAST_INTTOPTR == static_cast<int>(nir::CastKind::IntToPtr));
static_assert(NAUTILUS_IR_ATTR_NO_ARG_READ == static_cast<int>(nir::AttrNoArgRead));
static_assert(NAUTILUS_LOOP_VECTORIZE == nir::LOOP_VECTORIZE && NAUTILUS_LOOP_NO_VECTORIZE == nir::LOOP_NO_VECTORIZE);
static_assert(NAUTILUS_LOOP_NO_OVERLAP == nir::LOOP_NO_OVERLAP && nir::loopUnroll(NAUTILUS_LOOP_UNROLL(9)) == 9);
static_assert(NAUTILUS_IR_ATTR_NO_ARG_WRITE == static_cast<int>(nir::AttrNoArgWrite));
static_assert(NAUTILUS_IR_ATTR_NO_OTHER_READ == static_cast<int>(nir::AttrNoOtherRead));
static_assert(NAUTILUS_IR_ATTR_NO_OTHER_WRITE == static_cast<int>(nir::AttrNoOtherWrite));
static_assert(NAUTILUS_IR_ATTR_NO_UNWIND == static_cast<int>(nir::AttrNoUnwind));
static_assert(NAUTILUS_IR_ATTR_WILL_RETURN == static_cast<int>(nir::AttrWillReturn));
static_assert(NAUTILUS_IR_CALLEE_INTERNAL == static_cast<int>(nir::CalleeKind::Internal));
static_assert(NAUTILUS_IR_CALLEE_INTRINSIC == static_cast<int>(nir::CalleeKind::Intrinsic));

namespace {

using Module = NautilusOpaqueIrModule;
using Builder = NautilusOpaqueIrBuilder;

/// Every function being built and every state of a finished module has one of its own.
uint32_t nextRevision() {
	static std::atomic<uint32_t> next {1};
	return next.fetch_add(1, std::memory_order_relaxed);
}

constexpr NautilusIrValue NO_VALUE {0, 0};
constexpr NautilusIrBlock NO_BLOCK {0, 0};

template <typename Handle>
bool isNone(Handle handle) {
	return handle.revision == 0;
}

template <typename Handle>
void requireCurrent(Handle handle, uint32_t revision, const char* what) {
	if (handle.revision != revision) {
		throw ApiError(NAUTILUS_ERROR_STALE_HANDLE,
		               std::string("the ") + what +
		                   (isNone(handle) ? " is missing" : " belongs to another function, module or revision"));
	}
}

// ---- building ----------------------------------------------------------------------------------------------------

/// Runs a call that builds a part of @p module. Its first failure marks the module; the calls after that return
/// @p failure without doing anything.
template <typename R, typename F>
R building(NautilusIrModuleRef module, R failure, F&& body) noexcept {
	if (module != nullptr && module->building != nullptr && module->status != NAUTILUS_OK) {
		return failure;
	}
	bool ok = false;
	R result = guarded(failure, [&] {
		require(module != nullptr, "the module or the builder is NULL");
		check(module->building != nullptr, NAUTILUS_ERROR_INVALID_STATE, "the module is finished");
		R value = body(*module);
		ok = true;
		return value;
	});
	if (!ok && module != nullptr && module->building != nullptr) {
		module->status = lastErrorStatus();
		try {
			module->message = lastErrorMessage();
		} catch (...) {
			module->message.clear();
		}
	}
	return result;
}

template <typename F>
NautilusIrValue buildValue(NautilusIrBuilderRef builder, F&& body) noexcept {
	return building(builder != nullptr ? builder->module : nullptr, NO_VALUE, [&](Module&) { return body(*builder); });
}

template <typename F>
NautilusStatus buildStatus(NautilusIrBuilderRef builder, F&& body) noexcept {
	auto* module = builder != nullptr ? builder->module : nullptr;
	const bool ok = building(module, false, [&](Module&) {
		body(*builder);
		return true;
	});
	if (ok) {
		return NAUTILUS_OK;
	}
	return module != nullptr && module->building != nullptr ? module->status : lastErrorStatus();
}

nir::Module& tablesOf(Builder& b) {
	return *b.module->building;
}

/// The type word of a type of the core or of a plugin.
nir::TypeWord wordOf(NautilusType type) {
	if (isType(type)) {
		return typeWordOf(type);
	}
	require(extensionInfo(type) != nullptr, "not a type");
	return nir::makeTypeWord(static_cast<TypeId>(type - NAUTILUS_TYPE_EXTENSION));
}

nir::TypeWord valueWordOf(NautilusType type) {
	require(type != NAUTILUS_TYPE_VOID, "not the type of a value");
	return wordOf(type);
}

TypeId valueTypeOf(NautilusType type) {
	return nir::typeOf(valueWordOf(type));
}

uint32_t internSignature(nir::Module& m, NautilusType result, const NautilusType* params, size_t count) {
	require(params != nullptr || count == 0, "params is NULL");
	std::vector<nir::TypeWord> words;
	for (size_t i = 0; i < count; ++i) {
		words.push_back(valueWordOf(params[i]));
	}
	return m.internSignature(wordOf(result), words);
}

uint32_t internSymbol(nir::Module& m, nir::PointerKind kind, const NautilusIrSymbol& symbol) {
	const auto name = view(symbol.name);
	require(symbol.address != nullptr || !name.empty(), "the symbol has neither an address nor a name");
	const bool byName = symbol.address == nullptr;
	const bool address = kind == nir::PointerKind::TracedAddress;
	const auto provenance = address && !byName ? nir::Provenance::RawProcessValue : nir::Provenance::Literal;
	if (!byName) {
		m.module.processToken = nir::currentProcessToken();
	}
	return m.internPointer(nir::PointerRecord {
	    static_cast<uint8_t>(kind),
	    static_cast<uint8_t>(byName ? nir::PointerMode::PortableByName : nir::PointerMode::ProcessLocal),
	    static_cast<uint8_t>(provenance), 0, byName ? m.internName(name) : 0,
	    byName ? 0 : reinterpret_cast<uint64_t>(symbol.address), 0});
}

passes::MBlock& blockOf(Builder& b, NautilusIrBlock block) {
	requireCurrent(block, b.revision, "block");
	return b.code.blocks.at(block.id);
}

nir::Ref valueOf(const Builder& b, NautilusIrValue value) {
	requireCurrent(value, b.revision, "value");
	return value.id;
}

TypeId typeIn(Builder& b, nir::Ref ref) {
	return nir::isConstRef(ref) ? static_cast<TypeId>(tablesOf(b).consts.record(ref).type) : b.types.at(ref);
}

const Module::Callee& calleeOf(const Builder& b, NautilusIrCallee callee) {
	requireCurrent(callee, b.module->revision, "callee");
	return b.module->callees.at(callee.id);
}

bool isTerminator(const passes::MInst& inst) {
	const auto* info = nir::coreOpInfo(inst.inst.op);
	return info != nullptr && (info->flags & nir::OpTerminator) != 0;
}

/// Appends an instruction to @p block.
NautilusIrValue append(Builder& b, passes::MBlock& block, nir::Inst inst, std::vector<uint32_t> list = {}) {
	passes::MInst entry;
	entry.inst = inst;
	entry.list = std::move(list);
	entry.uid = b.code.freshUid();
	b.types.push_back(static_cast<TypeId>(inst.type));
	block.insts.push_back(std::move(entry));
	return {block.insts.back().uid, b.revision};
}

NautilusIrValue emit(Builder& b, Op op, TypeId type, uint8_t flags = 0, uint32_t x = 0, uint32_t y = 0, uint32_t z = 0,
                     std::vector<uint32_t> list = {}) {
	auto& block = b.code.blocks[b.current];
	check(block.insts.empty() || !isTerminator(block.insts.back()), NAUTILUS_ERROR_INVALID_STATE,
	      "the block ends already: position the builder in another one");
	return append(b, block, {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, x, y, z}, std::move(list));
}

uint8_t flagsOf(uint32_t flags) {
	require(flags <= 0xFF, "invalid flags");
	return static_cast<uint8_t>(flags);
}

void appendValues(const Builder& b, std::vector<uint32_t>& list, const NautilusIrValue* values, size_t count) {
	require(values != nullptr || count == 0, "the list of values is NULL");
	list.push_back(static_cast<uint32_t>(count));
	for (size_t i = 0; i < count; ++i) {
		list.push_back(valueOf(b, values[i]));
	}
}

uint32_t unwindOf(Builder& b, NautilusIrBlock unwind) {
	if (isNone(unwind)) {
		return nir::NO_CLEANUP;
	}
	require(blockOf(b, unwind).isPad(), "an exception goes to a landing pad only");
	return unwind.id;
}

NautilusIrValue constant(Builder& b, TypeId type, uint64_t bits) {
	return {tablesOf(b).consts.intern(type, nir::Provenance::Literal, bits), b.revision};
}

/// The words of the list of a call but the attributes of an indirect one.
std::vector<uint32_t> callList(Builder& b, const Module::Callee& callee, const NautilusIrValue* args, size_t count,
                               NautilusIrBlock unwind) {
	std::vector<uint32_t> list;
	appendValues(b, list, args, count);
	const bool mayThrow = (callee.attributes & nir::AttrNoUnwind) == 0;
	require(mayThrow || isNone(unwind), "the function does not throw, so its call has no landing pad");
	list.push_back(mayThrow ? unwindOf(b, unwind) : nir::NO_UNWIND);
	list.push_back(callee.thunk);
	return list;
}

TypeId resultOf(Builder& b, const Module::Callee& callee) {
	const auto& tables = tablesOf(b);
	return nir::typeOf(tables.signatures[callee.signature].result);
}

NautilusIrCallee addCallee(Module& m, nir::CalleeKind kind, uint32_t target, uint32_t signature, uint32_t attributes,
                           uint32_t thunk = NONE) {
	const auto index =
	    m.building->internCallee(nir::CalleeRecord {static_cast<uint8_t>(kind), {}, target, signature, attributes});
	m.callees.push_back({index, signature, attributes, thunk});
	return {static_cast<uint32_t>(m.callees.size() - 1), m.revision};
}

void requireAttributes(NautilusIrAttributes attributes) {
	require((attributes & ~nir::GUARANTEE_MASK) == 0, "invalid attributes");
}

// ---- finished modules --------------------------------------------------------------------------------------------

/// Makes @p nir the content of @p m, which starts a revision.
void replace(Module& m, std::shared_ptr<const nir::Module> nir) {
	std::vector<Module::Range> ranges;
	for (uint32_t f = 0; f < nir->functions.size(); ++f) {
		ranges.push_back({nir->functions[f].firstInst, nir->functions[f].firstBlock, f});
	}
	std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) { return a.firstInst < b.firstInst; });
	m.ranges = std::move(ranges);
	m.nir = std::move(nir);
	m.revision = nextRevision();
}

NautilusIrModuleRef finishedModule(nir::Module&& nir) {
	auto module = std::make_unique<Module>();
	replace(*module, std::make_shared<const nir::Module>(std::move(nir)));
	return module.release();
}

/// The content of a module that is finished, whether or not it verified.
const nir::Module& read(NautilusIrModuleRef module) {
	require(module != nullptr, "module is NULL");
	check(module->nir != nullptr, NAUTILUS_ERROR_INVALID_STATE, "the module is not finished");
	return *module->nir;
}

const std::shared_ptr<const nir::Module>& verified(NautilusIrModuleRef module) {
	require(module != nullptr, "module is NULL");
	if (module->status != NAUTILUS_OK) {
		throw ApiError(module->status, module->message, module->diagnostic);
	}
	(void) read(module);
	return module->nir;
}

/// Reads something of a finished module.
template <typename R, typename F>
R reading(NautilusIrModuleRef module, R failure, F&& body) noexcept {
	return guarded(failure, [&] { return body(read(module)); });
}

template <typename T>
size_t copyOut(const std::vector<T>& from, T* out, size_t capacity) {
	require(out != nullptr || capacity == 0, "out is NULL");
	std::copy_n(from.begin(), std::min(from.size(), capacity), out);
	return from.size();
}

const nir::FunctionRecord& functionOf(NautilusIrModuleRef module, NautilusIrFunction function) {
	requireCurrent(function, module->revision, "function");
	require(function.id < module->nir->functions.size(), "the function does not exist");
	return module->nir->functions[function.id];
}

const nir::BlockRecord& blockOf(NautilusIrModuleRef module, NautilusIrBlock block) {
	requireCurrent(block, module->revision, "block");
	require(block.id < module->nir->blocks.size(), "the block does not exist");
	return module->nir->blocks[block.id];
}

const nir::CalleeRecord& calleeOf(NautilusIrModuleRef module, NautilusIrCallee callee) {
	requireCurrent(callee, module->revision, "callee");
	require(callee.id < module->nir->callees.size(), "the callee does not exist");
	return module->nir->callees[callee.id];
}

/// The function whose part @p first (`firstInst` or `firstBlock`) contains the element @p id of its section.
const Module::Range& rangeOf(NautilusIrModuleRef module, uint32_t id, uint32_t Module::Range::* first) {
	const auto next = std::upper_bound(module->ranges.begin(), module->ranges.end(), id,
	                                   [&](uint32_t value, const auto& range) { return value < range.*first; });
	return *(next - 1);
}

/// An instruction of a finished module, with the function that its references are relative to.
struct Instruction {
	const nir::Inst& inst;
	const Module::Range& range;
	uint32_t revision;
	const nir::Module& nir;

	NautilusIrValue value(nir::Ref ref) const {
		return {nir::isConstRef(ref) ? ref : range.firstInst + ref, revision};
	}
	NautilusIrBlock block(uint32_t index) const {
		return {range.firstBlock + index, revision};
	}
	const uint32_t* list() const {
		return nir.extra.data() + inst.c;
	}
	bool is(Op op) const {
		return inst.op == static_cast<uint16_t>(op);
	}
};

bool isConstant(NautilusIrModuleRef module, NautilusIrValue value) {
	requireCurrent(value, module->revision, "value");
	if (nir::isConstRef(value.id)) {
		require(nir::constIndexOf(value.id) < module->nir->consts.size(), "the constant does not exist");
		return true;
	}
	require(value.id < module->nir->insts.size(), "the value does not exist");
	return false;
}

Instruction instructionOf(NautilusIrModuleRef module, NautilusIrValue value) {
	require(!isConstant(module, value), "the value is a constant, not an instruction");
	return {module->nir->insts[value.id], rangeOf(module, value.id, &Module::Range::firstInst), module->revision,
	        *module->nir};
}

std::vector<NautilusType> paramsOf(const nir::Module& m, uint32_t signature) {
	std::vector<NautilusType> types;
	const auto& s = m.signatures[signature];
	for (uint32_t i = 0; i < s.paramCount; ++i) {
		types.push_back(nautilus::capi::typeOf(m.paramType(s, i)));
	}
	return types;
}

/// The value of an option as the registry of options has it.
template <typename T>
nautilus::OptionValue registryValue(const T& value) {
	if constexpr (std::is_same_v<T, int>) {
		return int64_t {value};
	} else {
		return value;
	}
}

NautilusStringRef borrowed(std::string_view text) {
	return {text.data(), text.size()};
}
constexpr NautilusStringRef EMPTY {"", 0};

/// The name of a pointer entry that has one.
NautilusStringRef pointerName(const nir::Module& m, uint32_t index) {
	const auto& p = m.pointers[index];
	return p.mode == static_cast<uint8_t>(nir::PointerMode::PortableByName) ? borrowed(m.name(p.nameId)) : EMPTY;
}

/// The name of an entry of the extensions without its version.
NautilusStringRef extensionName(std::string_view full) {
	std::string_view name;
	uint32_t version = 0;
	return borrowed(ext::splitNameVersion(full, name, version) ? name : full);
}

} // namespace

extern "C" {

// ---- types -------------------------------------------------------------------------------------------------------

NautilusType nautilus_ir_extension_type(NautilusStringRef name) {
	return guarded(NautilusType {NAUTILUS_TYPE_VOID},
	               [&] { return NautilusType {NAUTILUS_TYPE_EXTENSION + findExtensionType(name)}; });
}

NautilusStringRef nautilus_ir_type_name(NautilusType type) {
	if (const auto* info = extensionInfo(type)) {
		return borrow(info->name);
	}
	return isType(type) ? nautilus_string_ref(nameOf(type)) : EMPTY;
}

size_t nautilus_ir_type_size(NautilusType type, uint32_t* align) {
	size_t size = 0;
	uint32_t alignment = 1;
	if (const auto* info = extensionInfo(type)) {
		size = info->size;
		alignment = info->align;
	} else if (isType(type) && type != NAUTILUS_TYPE_VOID) {
		const auto id = nir::typeOf(typeWordOf(type));
		size = nir::sizeOf(id);
		alignment = nir::alignOf(id);
	}
	if (align != nullptr) {
		*align = alignment;
	}
	return size;
}

// ---- modules -----------------------------------------------------------------------------------------------------

NautilusIrModuleRef nautilus_ir_module_create(void) {
	return guarded<NautilusIrModuleRef>(nullptr, [] {
		auto module = std::make_unique<Module>();
		module->building = std::make_shared<nir::Module>();
		module->revision = nextRevision();
		return module.release();
	});
}

void nautilus_ir_module_dispose(NautilusIrModuleRef module) {
	delete module;
}

NautilusStatus nautilus_ir_module_set_name(NautilusIrModuleRef module, NautilusStringRef name) {
	const bool ok = building(module, false, [&](Module& m) {
		require(!view(name).empty(), "the name of the module is empty");
		m.building->module.nameId = m.building->internName(view(name));
		return true;
	});
	return ok ? NautilusStatus {NAUTILUS_OK} : lastErrorStatus();
}

NautilusStatus nautilus_ir_module_finish(NautilusIrModuleRef module) {
	return status([&] {
		require(module != nullptr, "module is NULL");
		check(module->building != nullptr, NAUTILUS_ERROR_INVALID_STATE, "the module is finished");
		if (module->status == NAUTILUS_OK) {
			const bool ok = guarded(false, [&] {
				check(!module->builders.empty(), NAUTILUS_ERROR_INVALID_STATE, "the module has no functions");
				auto& nir = *module->building;
				for (auto& builder : module->builders) {
					passes::layoutBlocks(builder.code);
					reportAs(NAUTILUS_ERROR_VERIFICATION_FAILED, [&] { passes::encode(builder.code, nir); });
				}
				replace(*module, module->building);
				requireValid(nir);
				return true;
			});
			if (!ok) {
				module->status = lastErrorStatus();
				module->message = lastErrorMessage();
				module->diagnostic = lastErrorDiagnostic();
			}
		}
		module->building.reset();
		module->builders.clear();
		module->callees.clear();
		if (module->status != NAUTILUS_OK) {
			throw ApiError(module->status, module->message, module->diagnostic);
		}
	});
}

NautilusStatus nautilus_ir_print(NautilusIrModuleRef module, NautilusString* out) {
	return status([&] {
		require(out != nullptr, "out is NULL");
		*out = own(nir::print(read(module)));
	});
}

NautilusIrModuleRef nautilus_ir_parse(NautilusStringRef text) {
	return guarded<NautilusIrModuleRef>(nullptr, [&] {
		auto result = nir::parse(view(text), {.verify = false});
		if (result.error) {
			throw ApiError(NAUTILUS_ERROR_INVALID_ARGUMENT, result.error->str(),
			               std::string(nir::codeName(result.error->code)));
		}
		requireValid(*result.module);
		for (const auto& f : result.module->functions) {
			check(f.level == static_cast<uint8_t>(nir::Level::SSA), NAUTILUS_ERROR_INVALID_ARGUMENT,
			      "the text is not at the SSA level: nautilus_ir_from_module() converts a recorded module");
		}
		return finishedModule(std::move(*result.module));
	});
}

NautilusIrModuleRef nautilus_ir_from_module(NautilusModuleRef module) {
	return guarded<NautilusIrModuleRef>(nullptr, [&] {
		require(module != nullptr, "module is NULL");
		auto converted = nautilus::conversion::convert(*seal(module)->nir);
		converted.rebuildIndexes();
		return finishedModule(std::move(converted));
	});
}

NautilusStatus nautilus_ir_optimize(NautilusIrModuleRef module, NautilusOptionsRef options) {
	return status([&] {
		const auto& nir = *verified(module);
		auto which = passes::optionalPassesOf(optionsOf(options));
		if (options == nullptr) {
			which.inlining = which.licm = which.strengthReduction = true;
		}
		passes::PassManager manager;
		// (none of the plugins' passes: they are for the backend that compiles the module, which stays portable)
		passes::addOptionalPasses(manager, which);
		passes::PassContext context {optionsOf(options)};
		passes::PipelineReport report;
		auto optimized = manager.run(nir, context, report);
		replace(*module, optimized ? std::make_shared<const nir::Module>(std::move(*optimized)) : module->nir);
	});
}

NautilusStatus nautilus_ir_canonicalize(NautilusIrModuleRef module) {
	return status([&] {
		auto canonical = nir::canonicalize(*verified(module));
		canonical.rebuildIndexes();
		replace(*module, std::make_shared<const nir::Module>(std::move(canonical)));
	});
}

NautilusStatus nautilus_ir_hash(NautilusIrModuleRef module, NautilusOptionsRef options, NautilusString* out) {
	return status([&] {
		require(out != nullptr, "out is NULL");
		nautilus::OptionMap set;
		for (const auto& [name, value] : optionsOf(options).setOptions()) {
			set.emplace(name, std::visit([](const auto& v) { return registryValue(v); }, value));
		}
		*out = own(nir::structuralHash(*verified(module), nautilus::effectiveOptions(set)).hex());
	});
}

NautilusStatus nautilus_ir_save(NautilusIrModuleRef module, NautilusSymbolNamer namer, void* user, NautilusBytes* out) {
	return status([&] {
		require(out != nullptr, "out is NULL");
		const auto& nir = *verified(module);
		check(nir.imports.empty(), NAUTILUS_ERROR_UNAVAILABLE,
		      "an image contains the functions that the module imports: compile it and use nautilus_executable_save()");
		*out = own(nautilus::persist::writeModule(nir, namerOf(namer, user)));
	});
}

NautilusIrModuleRef nautilus_ir_load(const void* image, size_t size) {
	return guarded<NautilusIrModuleRef>(nullptr, [&] {
		require(image != nullptr, "image is NULL");
		auto result = nir::loadImage({static_cast<const uint8_t*>(image), size});
		if (!result.ok()) {
			throw ApiError(NAUTILUS_ERROR_INVALID_IMAGE, result.error->str(),
			               std::string(nir::codeName(result.error->code)));
		}
		result.module->rebuildIndexes();
		return finishedModule(std::move(*result.module));
	});
}

NautilusExecutableRef nautilus_ir_compile(NautilusEngineRef engine, NautilusIrModuleRef module,
                                          NautilusOptionsRef overrides) {
	return guarded<NautilusExecutableRef>(nullptr, [&] {
		require(engine != nullptr, "engine is NULL");
		const auto& source = verified(module);
		const auto options = compileOptions(engine, overrides);
		const auto nir = prepareModule(source, options);
		const auto callable = makeCallable(nir);
		for (const auto& import : callable.imports) {
			if (!import.attributes.noUnwind && import.captureThunk == nullptr) {
				throw ApiError(NAUTILUS_ERROR_LINK_FAILED, "the function '" + import.function + "' of the module '" +
				                                               import.module + "' may throw: import '" +
				                                               import.function + ADAPTER_SUFFIX + "' instead");
			}
		}
		auto persistence = std::make_shared<nautilus::persist::Persistence>();
		persistence->module = nir;
		return compileLinked(engine, callable, [&](const auto& state) {
			engine->engine.getCompiler().compileLoaded(callable.nir, persistence, options, state);
		});
	});
}

// ---- building: functions and callees -----------------------------------------------------------------------------

NautilusIrBuilderRef nautilus_ir_add_function(NautilusIrModuleRef module, NautilusStringRef name, NautilusType result,
                                              const NautilusType* params, size_t param_count, NautilusLinkage linkage,
                                              NautilusIrAttributes attributes) {
	return building<NautilusIrBuilderRef>(module, nullptr, [&](Module& m) {
		require(!view(name).empty(), "the name of the function is empty");
		require(linkage == NAUTILUS_LINKAGE_INTERNAL || linkage == NAUTILUS_LINKAGE_EXPORTED, "invalid linkage");
		requireAttributes(attributes);
		const auto signature = internSignature(*m.building, result, params, param_count);
		auto& b = m.builders.emplace_back();
		b.module = module;
		b.index = static_cast<uint32_t>(m.builders.size() - 1);
		b.revision = nextRevision();
		b.code.record.nameId = m.building->internName(view(name));
		b.code.record.signature = signature;
		b.code.record.attrs = attributes;
		b.code.record.level = static_cast<uint8_t>(nir::Level::SSA);
		b.code.record.visibility = static_cast<uint8_t>(
		    linkage == NAUTILUS_LINKAGE_EXPORTED ? nir::Visibility::Exported : nir::Visibility::Internal);
		nautilus_ir_append_block(&b, params, param_count);
		return &b;
	});
}

NautilusIrCallee nautilus_ir_callee_internal(NautilusIrModuleRef module, NautilusIrBuilderRef function) {
	return building(module, NautilusIrCallee {0, 0}, [&](Module& m) {
		require(function != nullptr, "function is NULL");
		check(function->module == module, NAUTILUS_ERROR_STALE_HANDLE, "the function belongs to another module");
		const auto& record = function->code.record;
		return addCallee(m, nir::CalleeKind::Internal, function->index, record.signature, record.attrs);
	});
}

NautilusIrCallee nautilus_ir_callee_native(NautilusIrModuleRef module, const NautilusIrSymbol* target,
                                           const NautilusIrSymbol* capture_thunk, NautilusType result,
                                           const NautilusType* params, size_t param_count,
                                           NautilusIrAttributes attributes) {
	return building(module, NautilusIrCallee {0, 0}, [&](Module& m) {
		requireAttributes(attributes);
		const bool mayThrow = (attributes & nir::AttrNoUnwind) == 0;
		require(!mayThrow || capture_thunk != nullptr, "a native function that may throw needs a capture thunk");
		const auto signature = internSignature(*m.building, result, params, param_count);
		const auto thunk = mayThrow ? internSymbol(*m.building, nir::PointerKind::CaptureThunk, *capture_thunk) : NONE;
		if (target == nullptr) {
			m.callees.push_back({NONE, signature, attributes, thunk});
			return NautilusIrCallee {static_cast<uint32_t>(m.callees.size() - 1), m.revision};
		}
		const auto pointer = internSymbol(*m.building, nir::PointerKind::Callee, *target);
		return addCallee(m, nir::CalleeKind::External, pointer, signature, attributes, thunk);
	});
}

NautilusIrCallee nautilus_ir_callee_imported(NautilusIrModuleRef module, NautilusStringRef module_name,
                                             NautilusStringRef name, NautilusType result, const NautilusType* params,
                                             size_t param_count, NautilusIrAttributes attributes) {
	return building(module, NautilusIrCallee {0, 0}, [&](Module& m) {
		require(!view(module_name).empty() && !view(name).empty(), "the name of the module or function is empty");
		requireAttributes(attributes);
		auto& nir = *m.building;
		const nir::ImportRecord record {nir.internName(view(module_name)), nir.internName(view(name)),
		                                internSignature(nir, result, params, param_count), attributes};
		const auto known = std::find_if(nir.imports.begin(), nir.imports.end(), [&](const auto& other) {
			return other.moduleNameId == record.moduleNameId && other.functionNameId == record.functionNameId;
		});
		require(known == nir.imports.end() || *known == record,
		        "the function is imported with another signature or other attributes before");
		const auto index =
		    known == nir.imports.end() ? nir.addImport(record) : static_cast<uint32_t>(known - nir.imports.begin());
		return addCallee(m, nir::CalleeKind::Imported, index, record.signature, attributes);
	});
}

NautilusIrCallee nautilus_ir_callee_intrinsic(NautilusIrModuleRef module, NautilusStringRef name) {
	return building(module, NautilusIrCallee {0, 0}, [&](Module& m) {
		const auto id = findIntrinsic(name);
		const auto& info = *ext::ExtensionRegistry::instance().intrinsic(id);
		const auto signature = m.building->internSignature(info.signature[0], std::span(info.signature).subspan(1));
		return addCallee(m, nir::CalleeKind::Intrinsic, nir::internIntrinsic(*m.building, id), signature, info.attrs);
	});
}

// ---- building: blocks --------------------------------------------------------------------------------------------

NautilusIrBlock nautilus_ir_entry_block(NautilusIrBuilderRef builder) {
	return building(builder != nullptr ? builder->module : nullptr, NO_BLOCK,
	                [&](Module&) { return NautilusIrBlock {0, builder->revision}; });
}

NautilusIrBlock nautilus_ir_append_block(NautilusIrBuilderRef builder, const NautilusType* params, size_t param_count) {
	return building(builder != nullptr ? builder->module : nullptr, NO_BLOCK, [&](Module&) {
		require(params != nullptr || param_count == 0, "params is NULL");
		require(param_count <= UINT16_MAX, "too many parameters");
		passes::MBlock block;
		block.uid = builder->code.freshBlockUid();
		auto& added = builder->code.blocks.emplace_back(std::move(block));
		for (uint32_t i = 0; i < param_count; ++i) {
			append(*builder, added,
			       {static_cast<uint16_t>(Op::BlockArg), static_cast<uint8_t>(valueTypeOf(params[i])), 0, i, 0, 0});
		}
		return NautilusIrBlock {added.uid, builder->revision};
	});
}

NautilusIrBlock nautilus_ir_append_landing_pad(NautilusIrBuilderRef builder) {
	const auto block = nautilus_ir_append_block(builder, nullptr, 0);
	if (!isNone(block)) {
		builder->code.blocks[block.id].flags = nir::BLOCK_LANDING_PAD;
	}
	return block;
}

NautilusIrValue nautilus_ir_block_param(NautilusIrBuilderRef builder, NautilusIrBlock block, uint32_t index) {
	return buildValue(builder, [&](Builder& b) {
		const auto& code = blockOf(b, block);
		require(index < code.argCount(), "the block has no such parameter");
		return NautilusIrValue {code.insts[index].uid, b.revision};
	});
}

NautilusStatus nautilus_ir_set_loop_attributes(NautilusIrBuilderRef builder, NautilusIrBlock block,
                                               NautilusLoopAttributes attributes) {
	return buildStatus(builder, [&](Builder& b) {
		auto& code = blockOf(b, block);
		require(nir::validLoopAttributes(attributes),
		        "unknown loop attributes, or NAUTILUS_LOOP_VECTORIZE with NAUTILUS_LOOP_NO_VECTORIZE");
		require(attributes == 0 || !code.isPad(), "a landing pad has no loop attributes");
		code.loop = attributes;
	});
}

NautilusStatus nautilus_ir_position_at_end(NautilusIrBuilderRef builder, NautilusIrBlock block) {
	return buildStatus(builder, [&](Builder& b) {
		const auto& code = blockOf(b, block);
		check(code.insts.empty() || !isTerminator(code.insts.back()), NAUTILUS_ERROR_INVALID_STATE,
		      "the block ends already");
		b.current = block.id;
	});
}

// ---- building: instructions --------------------------------------------------------------------------------------

NautilusIrValue nautilus_ir_const_int(NautilusIrBuilderRef builder, NautilusType type, int64_t value) {
	return buildValue(builder, [&](Builder& b) {
		const auto id = valueTypeOf(type);
		require(nir::isInteger(id), "not an integer type");
		const auto width = nir::sizeOf(id) * 8;
		const auto bits = static_cast<uint64_t>(value);
		const bool isSigned = type <= NAUTILUS_TYPE_I64;
		const auto truncated = width == 64 ? bits : bits & ((uint64_t {1} << width) - 1);
		const auto extended = isSigned && width != 64 ? static_cast<int64_t>(truncated << (64 - width)) >> (64 - width)
		                                              : static_cast<int64_t>(truncated);
		require(extended == value, "the constant does not fit its type");
		return constant(b, id, truncated);
	});
}

NautilusIrValue nautilus_ir_const_float(NautilusIrBuilderRef builder, NautilusType type, double value) {
	return buildValue(builder, [&](Builder& b) {
		require(type == NAUTILUS_TYPE_F32 || type == NAUTILUS_TYPE_F64, "not a floating-point type");
		return type == NAUTILUS_TYPE_F32 ? constant(b, TypeId::F32, std::bit_cast<uint32_t>(static_cast<float>(value)))
		                                 : constant(b, TypeId::F64, std::bit_cast<uint64_t>(value));
	});
}

NautilusIrValue nautilus_ir_const_bool(NautilusIrBuilderRef builder, bool value) {
	return buildValue(builder, [&](Builder& b) { return constant(b, TypeId::Bool, value ? 1 : 0); });
}

NautilusIrValue nautilus_ir_const_bytes(NautilusIrBuilderRef builder, NautilusType type, const void* bytes,
                                        size_t size) {
	return buildValue(builder, [&](Builder& b) {
		const auto* info = extensionInfo(type);
		require(info != nullptr, "not the type of a plugin");
		require(bytes != nullptr && size == info->size, "the constant needs as many bytes as its type");
		return NautilusIrValue {tablesOf(b).consts.internBytes(valueTypeOf(type), nir::Provenance::Literal,
		                                                       {static_cast<const std::byte*>(bytes), size},
		                                                       info->align),
		                        b.revision};
	});
}

NautilusIrValue nautilus_ir_build_op(NautilusIrBuilderRef builder, NautilusIrOp op, uint32_t flags,
                                     const NautilusIrValue* operands, size_t operand_count) {
	return buildValue(builder, [&](Builder& b) {
		const bool simple = (op >= NAUTILUS_IR_OP_ADD && op <= NAUTILUS_IR_OP_SELECT) || op == NAUTILUS_IR_OP_STORE;
		const auto* info = simple ? nir::coreOpInfo(static_cast<uint16_t>(op)) : nullptr;
		require(info != nullptr, "not an operation that nautilus_ir_build_op() makes");
		const bool division = op == NAUTILUS_IR_OP_DIV || op == NAUTILUS_IR_OP_REM;
		require(!division || (flags & NAUTILUS_IR_FLAG_CHECKED) == 0,
		        "a checked division is made by nautilus_ir_build_checked_div()");
		const size_t arity = 1 + (info->b == nir::OperandKind::Value) + (info->c == nir::OperandKind::Value);
		require(operands != nullptr && operand_count == arity, "the operation has another number of operands");
		uint32_t refs[3] = {0, 0, 0};
		for (size_t i = 0; i < arity; ++i) {
			refs[i] = valueOf(b, operands[i]);
		}
		auto type = typeIn(b, refs[op == NAUTILUS_IR_OP_SELECT ? 1 : 0]);
		if (op == NAUTILUS_IR_OP_CMP) {
			type = TypeId::Bool;
		} else if (op == NAUTILUS_IR_OP_STORE) {
			type = TypeId::Void;
		}
		return emit(b, static_cast<Op>(op), type, flagsOf(flags), refs[0], refs[1], refs[2]);
	});
}

NautilusIrValue nautilus_ir_build_compare(NautilusIrBuilderRef builder, NautilusIrPredicate predicate,
                                          NautilusIrValue left, NautilusIrValue right) {
	const NautilusIrValue operands[] = {left, right};
	return nautilus_ir_build_op(builder, NAUTILUS_IR_OP_CMP, static_cast<uint32_t>(predicate), operands, 2);
}

NautilusIrValue nautilus_ir_build_cast(NautilusIrBuilderRef builder, NautilusIrCastKind kind, NautilusIrValue value,
                                       NautilusType type) {
	return buildValue(builder, [&](Builder& b) {
		require(kind >= NAUTILUS_IR_CAST_SEXT && kind <= NAUTILUS_IR_CAST_INTTOPTR, "invalid kind of cast");
		return emit(b, Op::Cast, valueTypeOf(type), static_cast<uint8_t>(kind), valueOf(b, value));
	});
}

NautilusIrValue nautilus_ir_build_load(NautilusIrBuilderRef builder, NautilusType type, NautilusIrValue pointer) {
	return buildValue(builder,
	                  [&](Builder& b) { return emit(b, Op::Load, valueTypeOf(type), 0, valueOf(b, pointer)); });
}

NautilusIrValue nautilus_ir_build_checked_div(NautilusIrBuilderRef builder, NautilusIrOp op, uint32_t flags,
                                              NautilusIrValue left, NautilusIrValue right, NautilusIrBlock unwind) {
	return buildValue(builder, [&](Builder& b) {
		require(op == NAUTILUS_IR_OP_DIV || op == NAUTILUS_IR_OP_REM, "not a DIV or REM");
		const auto dividend = valueOf(b, left);
		return emit(b, static_cast<Op>(op), typeIn(b, dividend), flagsOf(flags | NAUTILUS_IR_FLAG_CHECKED), dividend,
		            valueOf(b, right), unwindOf(b, unwind));
	});
}

NautilusIrValue nautilus_ir_build_alloca(NautilusIrBuilderRef builder, uint32_t size, uint32_t align) {
	return buildValue(builder, [&](Builder& b) {
		b.code.allocas.push_back({size, align});
		return emit(b, Op::Alloca, TypeId::Ptr, 0, static_cast<uint32_t>(b.code.allocas.size() - 1));
	});
}

NautilusIrValue nautilus_ir_build_data(NautilusIrBuilderRef builder, const void* bytes, size_t size, uint32_t align) {
	return buildValue(builder, [&](Builder& b) {
		require(bytes != nullptr && size > 0, "a data object must not be empty");
		require(size <= UINT32_MAX, "a data object must be smaller than 4 GiB");
		require(std::has_single_bit(align) && align <= 4096, "the alignment must be a power of two of at most 4096");
		const auto data = std::span(static_cast<const std::byte*>(bytes), size);
		return emit(b, Op::DataAddr, TypeId::Ptr, 0, tablesOf(b).internData(data, align));
	});
}

NautilusIrValue nautilus_ir_build_binding(NautilusIrBuilderRef builder, NautilusStringRef name, uint32_t size,
                                          uint32_t align) {
	return buildValue(builder, [&](Builder& b) {
		require(!view(name).empty(), "the name of the binding is empty");
		require(std::has_single_bit(align), "the alignment must be a power of two");
		auto& nir = tablesOf(b);
		const auto nameId = nir.internName(view(name));
		const auto known = std::find_if(nir.bindings.begin(), nir.bindings.end(),
		                                [&](const auto& other) { return other.nameId == nameId; });
		require(known == nir.bindings.end() || (known->size == size && known->align == align),
		        "the module uses the binding with another size or alignment");
		const auto index = known == nir.bindings.end() ? nir.addBinding(nameId, TypeId::Void, size, align)
		                                               : static_cast<uint32_t>(known - nir.bindings.begin());
		return emit(b, Op::BindAddr, TypeId::Ptr, 0, index);
	});
}

NautilusIrValue nautilus_ir_build_pointer(NautilusIrBuilderRef builder, NautilusIrSymbol symbol) {
	return buildValue(builder, [&](Builder& b) {
		// the null pointer is no address of anything
		const bool null = symbol.address == nullptr && symbol.name.length == 0;
		const auto index = null ? NONE : internSymbol(tablesOf(b), nir::PointerKind::TracedAddress, symbol);
		return emit(b, Op::PtrConst, TypeId::Ptr, 0, index);
	});
}

NautilusIrValue nautilus_ir_build_function_address(NautilusIrBuilderRef builder, NautilusIrCallee callee) {
	return buildValue(builder, [&](Builder& b) {
		const auto index = calleeOf(b, callee).callee;
		require(index != NONE, "the callee has no target");
		return emit(b, Op::FuncAddr, TypeId::Ptr, 0, index);
	});
}

NautilusIrValue nautilus_ir_build_call(NautilusIrBuilderRef builder, NautilusIrCallee callee,
                                       const NautilusIrValue* args, size_t arg_count, NautilusIrBlock unwind) {
	return buildValue(builder, [&](Builder& b) {
		const auto& target = calleeOf(b, callee);
		require(target.callee != NONE, "the callee has no target");
		return emit(b, Op::Call, resultOf(b, target), 0, target.callee, 0, 0,
		            callList(b, target, args, arg_count, unwind));
	});
}

NautilusIrValue nautilus_ir_build_call_indirect(NautilusIrBuilderRef builder, NautilusIrCallee callee,
                                                NautilusIrValue target, const NautilusIrValue* args, size_t arg_count,
                                                NautilusIrBlock unwind) {
	return buildValue(builder, [&](Builder& b) {
		const auto& prototype = calleeOf(b, callee);
		require(prototype.callee == NONE, "the callee has a target");
		auto list = callList(b, prototype, args, arg_count, unwind);
		list.push_back(prototype.attributes);
		return emit(b, Op::CallIndirect, resultOf(b, prototype), 0, valueOf(b, target), prototype.signature, 0,
		            std::move(list));
	});
}

NautilusIrValue nautilus_ir_build_extension(NautilusIrBuilderRef builder, NautilusStringRef name, NautilusType result,
                                            uint32_t flags, const NautilusIrValue* operands, size_t operand_count) {
	return buildValue(builder, [&](Builder& b) {
		const auto type = nir::typeOf(wordOf(result));
		const auto opcode = findOperation(name);
		const auto& shape = ext::ExtensionRegistry::instance().op(opcode)->shape;
		uint32_t fields[3] = {0, 0, 0};
		std::vector<uint32_t> list;
		size_t next = 0;
		const ext::FieldKind kinds[3] = {shape.a, shape.b, shape.c};
		const auto isValue = [](ext::WordKind kind) {
			return kind == ext::WordKind::Value;
		};
		for (int f = 0; f < 3; ++f) {
			switch (kinds[f]) {
			case ext::FieldKind::Unused:
				break;
			case ext::FieldKind::Value:
			case ext::FieldKind::Const:
				require(next < operand_count && operands != nullptr, "the operation has more operands");
				fields[f] = valueOf(b, operands[next++]);
				break;
			case ext::FieldKind::List:
				check(std::ranges::all_of(shape.prefix, isValue) && std::ranges::all_of(shape.group, isValue),
				      NAUTILUS_ERROR_UNAVAILABLE, "the operation takes a list of other things than values");
				require(operands != nullptr || operand_count == 0, "operands is NULL");
				appendValues(b, list, operands + next, operand_count - next);
				next = operand_count;
				break;
			case ext::FieldKind::Imm:
				throw ApiError(NAUTILUS_ERROR_UNAVAILABLE, "the operation takes an immediate, which is no value");
			}
		}
		require(next == operand_count, "the operation has fewer operands");
		return emit(b, static_cast<Op>(opcode), type, flagsOf(flags), fields[0], fields[1], fields[2], std::move(list));
	});
}

NautilusStatus nautilus_ir_build_br(NautilusIrBuilderRef builder, NautilusIrBlock target, const NautilusIrValue* args,
                                    size_t arg_count) {
	return buildStatus(builder, [&](Builder& b) {
		(void) blockOf(b, target);
		std::vector<uint32_t> list;
		appendValues(b, list, args, arg_count);
		emit(b, Op::Br, TypeId::Void, 0, target.id, 0, 0, std::move(list));
	});
}

NautilusStatus nautilus_ir_build_cond_br(NautilusIrBuilderRef builder, NautilusIrValue condition,
                                         NautilusIrBlock true_target, const NautilusIrValue* true_args,
                                         size_t true_arg_count, NautilusIrBlock false_target,
                                         const NautilusIrValue* false_args, size_t false_arg_count) {
	return buildStatus(builder, [&](Builder& b) {
		(void) blockOf(b, true_target);
		(void) blockOf(b, false_target);
		std::vector<uint32_t> list {NONE}; // the probability is not known
		appendValues(b, list, true_args, true_arg_count);
		list.push_back(false_target.id);
		appendValues(b, list, false_args, false_arg_count);
		emit(b, Op::CondBr, TypeId::Void, 0, valueOf(b, condition), true_target.id, 0, std::move(list));
	});
}

NautilusStatus nautilus_ir_build_ret(NautilusIrBuilderRef builder, NautilusIrValue value) {
	return buildStatus(
	    builder, [&](Builder& b) { emit(b, Op::Ret, TypeId::Void, 0, isNone(value) ? NONE : valueOf(b, value)); });
}

NautilusStatus nautilus_ir_build_resume(NautilusIrBuilderRef builder) {
	return buildStatus(builder, [](Builder& b) { emit(b, Op::Resume, TypeId::Void); });
}

// ---- inspection --------------------------------------------------------------------------------------------------

NautilusStringRef nautilus_ir_module_name(NautilusIrModuleRef module) {
	return reading(module, EMPTY, [&](const nir::Module& m) {
		return m.module.nameId != NONE ? borrowed(m.name(m.module.nameId)) : EMPTY;
	});
}

size_t nautilus_ir_functions(NautilusIrModuleRef module, NautilusIrFunction* out, size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module& m) {
		std::vector<NautilusIrFunction> functions;
		for (uint32_t f = 0; f < m.functions.size(); ++f) {
			functions.push_back({f, module->revision});
		}
		return copyOut(functions, out, capacity);
	});
}

NautilusIrFunction nautilus_ir_find_function(NautilusIrModuleRef module, NautilusStringRef name) {
	return reading(module, NautilusIrFunction {0, 0}, [&](const nir::Module& m) {
		for (uint32_t f = 0; f < m.functions.size(); ++f) {
			if (m.name(m.functions[f].nameId) == view(name)) {
				return NautilusIrFunction {f, module->revision};
			}
		}
		return NautilusIrFunction {0, 0};
	});
}

NautilusStringRef nautilus_ir_function_name(NautilusIrModuleRef module, NautilusIrFunction function) {
	return reading(module, EMPTY,
	               [&](const nir::Module& m) { return borrowed(m.name(functionOf(module, function).nameId)); });
}

NautilusLinkage nautilus_ir_function_linkage(NautilusIrModuleRef module, NautilusIrFunction function) {
	return reading(module, NautilusLinkage {NAUTILUS_LINKAGE_INTERNAL}, [&](const nir::Module&) {
		const bool exported =
		    functionOf(module, function).visibility == static_cast<uint8_t>(nir::Visibility::Exported);
		return NautilusLinkage {exported ? NAUTILUS_LINKAGE_EXPORTED : NAUTILUS_LINKAGE_INTERNAL};
	});
}

NautilusIrAttributes nautilus_ir_function_attributes(NautilusIrModuleRef module, NautilusIrFunction function) {
	return reading(module, NautilusIrAttributes {0}, [&](const nir::Module&) {
		return NautilusIrAttributes {functionOf(module, function).attrs & nir::GUARANTEE_MASK};
	});
}

NautilusType nautilus_ir_function_result(NautilusIrModuleRef module, NautilusIrFunction function) {
	return reading(module, NautilusType {NAUTILUS_TYPE_VOID}, [&](const nir::Module& m) {
		return typeOf(m.signatures[functionOf(module, function).signature].result);
	});
}

size_t nautilus_ir_function_params(NautilusIrModuleRef module, NautilusIrFunction function, NautilusType* out,
                                   size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module& m) {
		return copyOut(paramsOf(m, functionOf(module, function).signature), out, capacity);
	});
}

size_t nautilus_ir_blocks(NautilusIrModuleRef module, NautilusIrFunction function, NautilusIrBlock* out,
                          size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module&) {
		const auto& f = functionOf(module, function);
		std::vector<NautilusIrBlock> blocks;
		for (uint32_t b = 0; b < f.blockCount; ++b) {
			blocks.push_back({f.firstBlock + b, module->revision});
		}
		return copyOut(blocks, out, capacity);
	});
}

bool nautilus_ir_block_is_landing_pad(NautilusIrModuleRef module, NautilusIrBlock block) {
	return reading(module, false,
	               [&](const nir::Module&) { return (blockOf(module, block).flags & nir::BLOCK_LANDING_PAD) != 0; });
}

NautilusLoopAttributes nautilus_ir_block_loop_attributes(NautilusIrModuleRef module, NautilusIrBlock block) {
	return reading(module, NautilusLoopAttributes {NAUTILUS_LOOP_NONE},
	               [&](const nir::Module&) { return NautilusLoopAttributes {blockOf(module, block).loop}; });
}

size_t nautilus_ir_instructions(NautilusIrModuleRef module, NautilusIrBlock block, NautilusIrValue* out,
                                size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module&) {
		const auto& record = blockOf(module, block);
		const auto first = rangeOf(module, block.id, &Module::Range::firstBlock).firstInst + record.first;
		std::vector<NautilusIrValue> values;
		for (uint32_t i = 0; i < record.count; ++i) {
			values.push_back({first + i, module->revision});
		}
		return copyOut(values, out, capacity);
	});
}

NautilusIrOp nautilus_ir_value_op(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, NautilusIrOp {NAUTILUS_IR_OP_UNKNOWN}, [&](const nir::Module& m) -> NautilusIrOp {
		if (isConstant(module, value)) {
			return NAUTILUS_IR_OP_CONSTANT;
		}
		const auto op = m.insts[value.id].op;
		return op >= nir::FIRST_EXTENSION_OP ? NautilusIrOp {NAUTILUS_IR_OP_EXTENSION} : NautilusIrOp {op};
	});
}

NautilusType nautilus_ir_value_type(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, NautilusType {NAUTILUS_TYPE_VOID}, [&](const nir::Module& m) {
		const auto type = isConstant(module, value) ? m.consts.record(value.id).type : m.insts[value.id].type;
		return typeOf(nir::makeTypeWord(static_cast<TypeId>(type)));
	});
}

uint32_t nautilus_ir_value_flags(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, 0u, [&](const nir::Module&) { return uint32_t {instructionOf(module, value).inst.flags}; });
}

size_t nautilus_ir_value_operands(NautilusIrModuleRef module, NautilusIrValue value, NautilusIrValue* out,
                                  size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module& m) {
		const auto i = instructionOf(module, value);
		std::vector<NautilusIrValue> operands;
		if (i.is(Op::CondBr)) {
			operands.push_back(i.value(i.inst.a));
		} else if (!i.is(Op::Br)) {
			nir::forEachRef(i.inst, m.extra.data(), nir::Level::SSA,
			                [&](const uint32_t& ref) { operands.push_back(i.value(ref)); });
		}
		return copyOut(operands, out, capacity);
	});
}

uint64_t nautilus_ir_constant_bits(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, uint64_t {0}, [&](const nir::Module& m) {
		require(isConstant(module, value), "the value is no constant");
		check(!nir::isExtension(static_cast<TypeId>(m.consts.record(value.id).type)), NAUTILUS_ERROR_TYPE_MISMATCH,
		      "nautilus_ir_constant_bytes() reads the constants of the types of plugins");
		return m.consts.record(value.id).bits;
	});
}

size_t nautilus_ir_constant_bytes(NautilusIrModuleRef module, NautilusIrValue value, void* out, size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module& m) {
		require(isConstant(module, value), "the value is no constant");
		require(out != nullptr || capacity == 0, "out is NULL");
		const auto& record = m.consts.record(value.id);
		const auto size = nautilus_ir_type_size(nautilus_ir_value_type(module, value), nullptr);
		// the low bytes of a scalar come first on every target
		static_assert(std::endian::native == std::endian::little);
		const auto bytes = nir::isExtension(static_cast<TypeId>(record.type))
		                       ? m.consts.wideBytes(record, size)
		                       : std::as_bytes(std::span(&record.bits, 1)).first(size);
		std::copy_n(bytes.begin(), std::min(size, capacity), static_cast<std::byte*>(out));
		return size;
	});
}

size_t nautilus_ir_successors(NautilusIrModuleRef module, NautilusIrValue terminator, NautilusIrBlock* out,
                              size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module&) {
		const auto i = instructionOf(module, terminator);
		std::vector<NautilusIrBlock> successors;
		if (i.is(Op::Br)) {
			successors = {i.block(i.inst.a)};
		} else if (i.is(Op::CondBr)) {
			successors = {i.block(i.inst.b), i.block(nir::condBrList(i.list()).falseBlock())};
		}
		return copyOut(successors, out, capacity);
	});
}

size_t nautilus_ir_successor_args(NautilusIrModuleRef module, NautilusIrValue terminator, size_t successor,
                                  NautilusIrValue* out, size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module&) {
		const auto i = instructionOf(module, terminator);
		require((i.is(Op::Br) && successor < 1) || (i.is(Op::CondBr) && successor < 2), "there is no such successor");
		const uint32_t* list = i.list();
		if (i.is(Op::CondBr)) {
			list += successor == 0 ? 1 : 3 + list[1];
		}
		std::vector<NautilusIrValue> args;
		for (uint32_t a = 0; a < list[0]; ++a) {
			args.push_back(i.value(list[1 + a]));
		}
		return copyOut(args, out, capacity);
	});
}

NautilusIrBlock nautilus_ir_unwind_block(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, NO_BLOCK, [&](const nir::Module&) {
		const auto i = instructionOf(module, value);
		auto unwind = nir::NO_UNWIND;
		if (i.is(Op::Call) || i.is(Op::CallIndirect)) {
			unwind = i.list()[1 + i.list()[0]];
		} else if ((i.is(Op::Div) || i.is(Op::Rem)) && (i.inst.flags & NAUTILUS_IR_FLAG_CHECKED) != 0) {
			unwind = i.inst.c;
		}
		return unwind == nir::NO_UNWIND || unwind == nir::NO_CLEANUP ? NO_BLOCK : i.block(unwind);
	});
}

NautilusIrCallee nautilus_ir_value_callee(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, NautilusIrCallee {0, 0}, [&](const nir::Module&) {
		const auto i = instructionOf(module, value);
		require(i.is(Op::Call) || i.is(Op::FuncAddr), "the instruction names no callee");
		return NautilusIrCallee {i.inst.a, module->revision};
	});
}

NautilusIrCalleeKind nautilus_ir_callee_kind(NautilusIrModuleRef module, NautilusIrCallee callee) {
	return reading(module, NautilusIrCalleeKind {NAUTILUS_IR_CALLEE_INTERNAL},
	               [&](const nir::Module&) { return NautilusIrCalleeKind {calleeOf(module, callee).kind}; });
}

NautilusStringRef nautilus_ir_callee_name(NautilusIrModuleRef module, NautilusIrCallee callee) {
	return reading(module, EMPTY, [&](const nir::Module& m) {
		const auto& c = calleeOf(module, callee);
		switch (static_cast<nir::CalleeKind>(c.kind)) {
		case nir::CalleeKind::Internal:
			return borrowed(m.name(m.functions[c.target].nameId));
		case nir::CalleeKind::External:
			return pointerName(m, c.target);
		case nir::CalleeKind::Imported:
			return borrowed(m.name(m.imports[c.target].functionNameId));
		case nir::CalleeKind::Intrinsic:
			return extensionName(m.name(m.extensions[c.target].nameId));
		}
		return EMPTY;
	});
}

NautilusStringRef nautilus_ir_callee_module(NautilusIrModuleRef module, NautilusIrCallee callee) {
	return reading(module, EMPTY, [&](const nir::Module& m) {
		const auto& c = calleeOf(module, callee);
		const bool imported = c.kind == static_cast<uint8_t>(nir::CalleeKind::Imported);
		return imported ? borrowed(m.name(m.imports[c.target].moduleNameId)) : EMPTY;
	});
}

NautilusIrFunction nautilus_ir_callee_function(NautilusIrModuleRef module, NautilusIrCallee callee) {
	return reading(module, NautilusIrFunction {0, 0}, [&](const nir::Module&) {
		const auto& c = calleeOf(module, callee);
		const bool internal = c.kind == static_cast<uint8_t>(nir::CalleeKind::Internal);
		return internal ? NautilusIrFunction {c.target, module->revision} : NautilusIrFunction {0, 0};
	});
}

NautilusIrAttributes nautilus_ir_callee_attributes(NautilusIrModuleRef module, NautilusIrCallee callee) {
	return reading(module, NautilusIrAttributes {0}, [&](const nir::Module&) {
		return NautilusIrAttributes {calleeOf(module, callee).attrs & nir::GUARANTEE_MASK};
	});
}

NautilusType nautilus_ir_callee_result(NautilusIrModuleRef module, NautilusIrCallee callee) {
	return reading(module, NautilusType {NAUTILUS_TYPE_VOID}, [&](const nir::Module& m) {
		return typeOf(m.signatures[calleeOf(module, callee).signature].result);
	});
}

size_t nautilus_ir_callee_params(NautilusIrModuleRef module, NautilusIrCallee callee, NautilusType* out,
                                 size_t capacity) {
	return reading(module, size_t {0}, [&](const nir::Module& m) {
		return copyOut(paramsOf(m, calleeOf(module, callee).signature), out, capacity);
	});
}

NautilusStringRef nautilus_ir_symbol_name(NautilusIrModuleRef module, NautilusIrValue value) {
	return reading(module, EMPTY, [&](const nir::Module& m) {
		const auto i = instructionOf(module, value);
		if (i.inst.op >= nir::FIRST_EXTENSION_OP) {
			const auto* info = ext::ExtensionRegistry::instance().op(i.inst.op);
			return info != nullptr ? borrow(info->name) : EMPTY;
		}
		if (i.is(Op::BindAddr)) {
			return borrowed(m.name(m.bindings[i.inst.a].nameId));
		}
		return i.is(Op::PtrConst) && i.inst.a != NONE ? pointerName(m, i.inst.a) : EMPTY;
	});
}

const void* nautilus_ir_memory(NautilusIrModuleRef module, NautilusIrValue value, size_t* size, uint32_t* align) {
	return reading<const void*>(module, nullptr, [&](const nir::Module& m) -> const void* {
		const auto i = instructionOf(module, value);
		const auto describe = [&](size_t bytes, uint32_t alignment) {
			if (size != nullptr) {
				*size = bytes;
			}
			if (align != nullptr) {
				*align = alignment;
			}
		};
		if (i.is(Op::DataAddr)) {
			const auto& data = m.data[i.inst.a];
			describe(data.size, data.align);
			return m.dataBytes.data() + data.byteOffset;
		}
		if (i.is(Op::Alloca)) {
			const auto& slot = m.allocas[m.functions[i.range.function].firstAlloca + i.inst.a];
			describe(slot.size, slot.align);
		} else if (i.is(Op::BindAddr)) {
			describe(m.bindings[i.inst.a].size, m.bindings[i.inst.a].align);
		} else {
			require(false, "the instruction is no address of memory");
		}
		return nullptr;
	});
}

} // extern "C"
