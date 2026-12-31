#include "WasmLowering.hpp"
#include "VectorWriter.hpp"
#include "WasmWriter.hpp"
#include "nautilus/nir/ControlFlow.hpp"
#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Operands.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <map>
#include <queue>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace nautilus::wasm::detail {

using nir::CalleeKind;
using nir::NONE;
using N = nir::Op;
using nir::TypeId;

namespace {

/// An inlined value may hold inlined values in turn; a chain is cut here, so that the lowering and the validator of an
/// engine do not recurse deeper.
constexpr uint32_t MAX_INLINE_DEPTH = 24;

/// The address of the first data object of a self-contained module without a stack: not 0, which is the null pointer.
constexpr uint64_t FIRST_ADDRESS = 1024;
constexpr uint64_t PAGE_BYTES = 65536;

uint64_t alignUp(uint64_t value, uint64_t align) {
	return (value + align - 1) & ~(align - 1);
}

ValueType publicType(ValType type) {
	switch (type) {
	case ValType::I32:
		return ValueType::I32;
	case ValType::I64:
		return ValueType::I64;
	case ValType::F32:
		return ValueType::F32;
	case ValType::V128:
		return ValueType::V128;
	default:
		return ValueType::F64;
	}
}

ValType binaryType(ValueType type) {
	switch (type) {
	case ValueType::I32:
		return ValType::I32;
	case ValueType::I64:
		return ValType::I64;
	case ValueType::F32:
		return ValType::F32;
	case ValueType::V128:
		return ValType::V128;
	default:
		return ValType::F64;
	}
}

/// The type of a value in a signature as the section `nautilus` spells it: with the sign that NIR keeps for a narrow
/// integer, which the types of WebAssembly have lost. Null for one that is not a core type.
const char* interfaceType(nir::TypeWord word) {
	const bool isUnsigned = nir::extKindOf(word) == nir::ExtKind::Zext;
	switch (nir::typeOf(word)) {
	case TypeId::Bool:
		return "bool";
	case TypeId::I8:
		return isUnsigned ? "u8" : "i8";
	case TypeId::I16:
		return isUnsigned ? "u16" : "i16";
	case TypeId::I32:
		return isUnsigned ? "u32" : "i32";
	case TypeId::I64:
		return "i64";
	case TypeId::F32:
		return "f32";
	case TypeId::F64:
		return "f64";
	case TypeId::Ptr:
		return "ptr";
	default:
		return nullptr;
	}
}

std::string jsonString(std::string_view text) {
	std::string out = "\"";
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			out += '\\';
			out += c;
		} else if (static_cast<unsigned char>(c) < 0x20) {
			constexpr std::string_view digits = "0123456789abcdef";
			out += "\\u00";
			out += digits[static_cast<unsigned char>(c) >> 4];
			out += digits[c & 0xF];
		} else {
			out += c;
		}
	}
	return out + '"';
}

std::string jsonType(nir::TypeWord word) {
	const char* name = interfaceType(word);
	return name == nullptr ? "null" : jsonString(name);
}

bool isNarrow(TypeId type) {
	return type == TypeId::I8 || type == TypeId::I16;
}

uint32_t maskOf(TypeId type) {
	return type == TypeId::I8 ? 0xFFu : 0xFFFFu;
}

/// What an intrinsic is in WebAssembly, if it has an instruction for it.
enum class Inline : uint8_t {
	None,
	MemoryCopy, ///< memory.copy; the result is the destination
	MemoryFill,
	Float,              ///< a float instruction, `operation` from F32_ABS
	CountLeadingZeros,  ///< of any width
	CountTrailingZeros, ///< of any width
	Integer,            ///< an integer instruction of 32 or 64 bits, `operation` from I32_CLZ
	Nothing,            ///< a hint: the arguments are evaluated and dropped
};

struct KnownIntrinsic {
	std::string_view name;
	Inline kind;
	uint8_t operation;
	TypeId result;
	uint8_t paramCount;
	TypeId params[3];
};

/// By name, with the signature that the registration of the intrinsic gives it: a module that declares the name with
/// another one keeps the import. `round` is missing (WebAssembly rounds halves to even only), as are the rotations and
/// byte swaps of narrow integers.
constexpr KnownIntrinsic KNOWN_INTRINSICS[] = {
    {"core.memcpy", Inline::MemoryCopy, 0, TypeId::Ptr, 3, {TypeId::Ptr, TypeId::Ptr, TypeId::I64}},
    {"core.memmove", Inline::MemoryCopy, 0, TypeId::Ptr, 3, {TypeId::Ptr, TypeId::Ptr, TypeId::I64}},
    {"core.memset", Inline::MemoryFill, 0, TypeId::Ptr, 3, {TypeId::Ptr, TypeId::I32, TypeId::I64}},
#define NAUTILUS_WASM_FLOAT(fn, operation, count)                                                                      \
	{"std." fn "_f32", Inline::Float, operation, TypeId::F32, count, {TypeId::F32, TypeId::F32}}, {                    \
		"std." fn "_f64", Inline::Float, operation, TypeId::F64, count, {                                              \
			TypeId::F64, TypeId::F64                                                                                   \
		}                                                                                                              \
	}
    NAUTILUS_WASM_FLOAT("fabs", op::FABS, 1),
    NAUTILUS_WASM_FLOAT("sqrt", op::FSQRT, 1),
    NAUTILUS_WASM_FLOAT("ceil", op::FCEIL, 1),
    NAUTILUS_WASM_FLOAT("floor", op::FFLOOR, 1),
    NAUTILUS_WASM_FLOAT("trunc", op::FTRUNC, 1),
    // in the default rounding mode, which is the only one WebAssembly has
    NAUTILUS_WASM_FLOAT("rint", op::FNEAREST, 1),
    NAUTILUS_WASM_FLOAT("nearbyint", op::FNEAREST, 1),
    NAUTILUS_WASM_FLOAT("copysign", op::FCOPYSIGN, 2),
#undef NAUTILUS_WASM_FLOAT
#define NAUTILUS_WASM_COUNT(fn, kind, operation)                                                                       \
	{"std." fn "_u8", kind, operation, TypeId::I8, 1, {TypeId::I8}},                                                   \
	    {"std." fn "_u16", kind, operation, TypeId::I16, 1, {TypeId::I16}},                                            \
	    {"std." fn "_u32", kind, operation, TypeId::I32, 1, {TypeId::I32}}, {                                          \
		"std." fn "_u64", kind, operation, TypeId::I64, 1, {                                                           \
			TypeId::I64                                                                                                \
		}                                                                                                              \
	}
    NAUTILUS_WASM_COUNT("countl_zero", Inline::CountLeadingZeros, op::CLZ),
    NAUTILUS_WASM_COUNT("countr_zero", Inline::CountTrailingZeros, op::CTZ),
    // a narrow value has its upper bits clear, so its count is that of the 32 bits
    NAUTILUS_WASM_COUNT("popcount", Inline::Integer, op::POPCNT),
#undef NAUTILUS_WASM_COUNT
    // the amount counts modulo the width in C++ and in WebAssembly
    {"std.rotl_u32", Inline::Integer, op::ROTL, TypeId::I32, 2, {TypeId::I32, TypeId::I32}},
    {"std.rotl_u64", Inline::Integer, op::ROTL, TypeId::I64, 2, {TypeId::I64, TypeId::I64}},
    {"std.rotr_u32", Inline::Integer, op::ROTR, TypeId::I32, 2, {TypeId::I32, TypeId::I32}},
    {"std.rotr_u64", Inline::Integer, op::ROTR, TypeId::I64, 2, {TypeId::I64, TypeId::I64}},
#define NAUTILUS_WASM_PREFETCH(name)                                                                                   \
	{"builtin.prefetch_read_" name, Inline::Nothing, 0, TypeId::Void, 1, {TypeId::Ptr}}, {                             \
		"builtin.prefetch_write_" name, Inline::Nothing, 0, TypeId::Void, 1, {                                         \
			TypeId::Ptr                                                                                                \
		}                                                                                                              \
	}
    NAUTILUS_WASM_PREFETCH("none"),
    NAUTILUS_WASM_PREFETCH("low"),
    NAUTILUS_WASM_PREFETCH("moderate"),
    NAUTILUS_WASM_PREFETCH("high"),
#undef NAUTILUS_WASM_PREFETCH
};

class Lowering {
public:
	Lowering(const nir::Module& module, const Options& options, const HostProcess* process)
	    : m_(module), options_(options), process_(process), address_(options.memory64 ? ValType::I64 : ValType::I32),
	      pointer_(process != nullptr ? ValType::I64 : address_),
	      vectors_(module, code_,
	               {.value = [this](nir::Ref ref) { emitValue(ref); },
	                .address = [this](nir::Ref ref) { emitAddress(ref); },
	                .firstLocal = [this](nir::Ref ref) { return local_[ref]; },
	                .newLocal = [this](ValType type) { return newLocal(type); }},
	               {.memory64 = options.memory64,
	                .packTable = process != nullptr ? addressOf(process->packTable) : 0,
	                .readableNull = process != nullptr || !options.importMemory}) {
		if (process_ != nullptr && !options.importMemory) {
			broken("a module for this process has its memory");
		}
	}

	Module run() {
		for (uint32_t f = 0; f < m_.functions.size(); ++f) {
			if (m_.functions[f].level != static_cast<uint8_t>(nir::Level::SSA)) {
				throw WasmError("level", "the function '" + std::string(m_.name(m_.functions[f].nameId)) +
				                             "' is not at the SSA level");
			}
		}
		scan();
		layout();
		Bytes code;
		code.u32(m_.functions.size());
		for (uint32_t f = 0; f < m_.functions.size(); ++f) {
			lowerFunction(f);
			code.sized(function_);
		}
		return assemble(code);
	}

private:
	const nir::Module& m_;
	const Options& options_;
	const HostProcess* const process_;
	/// The type of an address of the memory where it is accessed. Inside a function a `ptr` is an `i64` in both modes,
	/// so that arithmetic on addresses is the 64-bit arithmetic of NIR; a 32-bit memory takes the lower half.
	const ValType address_;
	/// The type of a `ptr` in a signature, of the stack pointer, and of the globals that hold addresses. It is
	/// `address_`, except in a process with 64-bit pointers in a 32-bit memory.
	const ValType pointer_;

	// ---- the module ------------------------------------------------------------------------------------------

	std::vector<FunctionType> types_;
	/// The imports by kind; the binary lists the linkage, then the globals, then the functions.
	std::vector<Import> functionImports_, globalImports_;
	std::vector<uint32_t> functionImportTypes_;
	std::vector<std::string> functionImportInterfaces_; ///< the signatures, for the section `nautilus`
	std::map<std::pair<std::string, std::string>, uint32_t> functionImportIndex_;
	/// Per callee: the function index of an external, intrinsic or imported callee, NONE while it is not used.
	std::vector<uint32_t> calleeImport_;
	/// Per callee: the instruction that a call of it is, if it is an intrinsic that has one.
	std::vector<const KnownIntrinsic*> calleeInline_;
	/// Per callee: its position in the element segment, NONE if its address is never taken.
	std::vector<uint32_t> calleeSlot_;
	std::vector<uint32_t> elements_; ///< callee indices in slot order
	std::vector<uint32_t> bindingGlobal_, pointerGlobal_;
	uint32_t throwArith_ = NONE, fmod_ = NONE;
	uint32_t stackPointer_ = NONE, memoryBase_ = NONE, tableBase_ = NONE;
	/// A function reads the stack pointer (it has stack slots, or landing pads that restore it); one has stack slots.
	bool usesStack_ = false, hasSlots_ = false;
	bool usesTable_ = false, usesData_ = false;
	uint64_t dataBase_ = 0, stackTop_ = 0, heapBase_ = 0;
	uint32_t dataAlign_ = 1;

	/// A valid module never gets here: the mistake is one of Nautilus, not of the caller.
	[[noreturn]] static void broken(const std::string& what) {
		throw std::logic_error("wasm: " + what);
	}

	[[noreturn]] void unsupported(const std::string& what) const {
		throw WasmError("unsupported", what);
	}

	ValType valueType(TypeId type) const {
		switch (type) {
		case TypeId::Bool:
		case TypeId::I8:
		case TypeId::I16:
		case TypeId::I32:
			return ValType::I32;
		case TypeId::I64:
		case TypeId::Ptr:
			return ValType::I64;
		case TypeId::F32:
			return ValType::F32;
		case TypeId::F64:
			return ValType::F64;
		default:
			throw WasmError("extension", "a value of an extension type; legalize the module first");
		}
	}

	/// The type of a value in a signature.
	ValType abiType(TypeId type) const {
		return type == TypeId::Ptr ? pointer_ : valueType(type);
	}
	bool narrowAddress() const {
		return address_ == ValType::I32;
	}
	bool narrowPointer() const {
		return pointer_ == ValType::I32;
	}
	/// Whether the function table has 64-bit indices: that of a process with a 64-bit memory.
	bool wideTable() const {
		return process_ != nullptr && options_.memory64;
	}

	FunctionType functionType(const nir::SignatureRecord& signature) const {
		FunctionType type;
		for (uint32_t p = 0; p < signature.paramCount; ++p) {
			const TypeId param = nir::typeOf(m_.paramType(signature, p));
			if (VectorWriter::isVector(param)) {
				type.params.insert(type.params.end(), VectorWriter::partsOf(param), ValueType::V128);
			} else {
				type.params.push_back(publicType(abiType(param)));
			}
		}
		if (const TypeId result = nir::typeOf(signature.result); VectorWriter::isVector(result)) {
			if (VectorWriter::partsOf(result) != 1) {
				throw WasmError("extension", "a function that returns a vector of more than 16 bytes");
			}
			type.result = ValueType::V128;
		} else if (result != TypeId::Void) {
			type.result = publicType(abiType(nir::typeOf(signature.result)));
		}
		return type;
	}

	uint32_t typeIndex(const FunctionType& type) {
		const auto it = std::find(types_.begin(), types_.end(), type);
		if (it != types_.end()) {
			return static_cast<uint32_t>(it - types_.begin());
		}
		types_.push_back(type);
		return static_cast<uint32_t>(types_.size() - 1);
	}

	/// `"params":["ptr","i64"],"result":"i64"`; the result of a function without one is null.
	std::string interfaceOf(const nir::SignatureRecord& signature) const {
		std::string out = "\"params\":[";
		for (uint32_t p = 0; p < signature.paramCount; ++p) {
			out += (p == 0 ? "" : ",") + jsonType(m_.paramType(signature, p));
		}
		return out + "],\"result\":" + jsonType(signature.result);
	}

	uint32_t importFunction(const std::string& module, const std::string& name, Import::Role role,
	                        const FunctionType& type, std::string description) {
		const uint32_t index = typeIndex(type);
		// one name may be called with several signatures; each is an import of its own
		const auto key = std::make_pair(module + '\0' + name, std::to_string(index));
		if (const auto it = functionImportIndex_.find(key); it != functionImportIndex_.end()) {
			return it->second;
		}
		Import import;
		import.module = module;
		import.name = name;
		import.kind = Import::Kind::Function;
		import.role = role;
		import.type = type;
		functionImports_.push_back(std::move(import));
		functionImportTypes_.push_back(index);
		functionImportInterfaces_.push_back(std::move(description));
		const auto function = static_cast<uint32_t>(functionImports_.size() - 1);
		functionImportIndex_.emplace(key, function);
		return function;
	}

	uint32_t importGlobal(const std::string& name, Import::Role role, ValType type, bool isMutable, uint32_t size = 0,
	                      uint32_t align = 1) {
		Import import;
		import.module = options_.importModule;
		import.name = name;
		import.kind = Import::Kind::Global;
		import.role = role;
		import.globalType = publicType(type);
		import.mutableGlobal = isMutable;
		import.size = size;
		import.align = align;
		globalImports_.push_back(std::move(import));
		return static_cast<uint32_t>(globalImports_.size() - 1);
	}

	/// The name of a `pointers` entry, which is all that another process can know of it.
	std::string pointerName(uint32_t index, const char* what) const {
		const auto& pointer = m_.pointers.at(index);
		if (pointer.mode != static_cast<uint8_t>(nir::PointerMode::PortableByName)) {
			const bool raw = pointer.mode == static_cast<uint8_t>(nir::PointerMode::ProcessLocal);
			throw WasmError("pointer.processLocal",
			                std::string("the ") + what + " #p" + std::to_string(index) +
			                    (raw ? " is a raw address of this process" : " is an offset in a native object") +
			                    "; WebAssembly takes it by name, so give it one with a SymbolNamer");
		}
		return std::string(m_.name(pointer.nameId));
	}

	static uint64_t addressOf(const void* pointer) {
		return reinterpret_cast<uintptr_t>(pointer);
	}
	uint32_t importFromTable(const void* function, const FunctionType& type, std::string description) {
		return importFunction(HostProcess::MODULE, std::to_string(addressOf(function)), Import::Role::NativeFunction,
		                      type, std::move(description));
	}
	/// The address of a callee whose address is known while the module is lowered.
	const void* calleeAddress(const nir::CalleeRecord& callee) const {
		switch (static_cast<CalleeKind>(callee.kind)) {
		case CalleeKind::Internal:
			return process_->function(callee.target);
		case CalleeKind::External:
			return process_->pointer(callee.target);
		case CalleeKind::Intrinsic:
			return process_->intrinsic(static_cast<uint32_t>(&callee - m_.callees.data()));
		default:
			unsupported("the address of an imported function");
		}
	}
	/// The signature of the thunk of an imported callee: the address to call comes first.
	static FunctionType thunkType(FunctionType type) {
		type.params.insert(type.params.begin(), ValueType::I64);
		return type;
	}

	uint32_t calleeFunction(uint32_t index) {
		const auto& callee = m_.callees.at(index);
		if (callee.kind == static_cast<uint8_t>(CalleeKind::Internal)) {
			return NONE; // known once the imports are counted
		}
		if (process_ != nullptr && callee.kind == static_cast<uint8_t>(CalleeKind::Imported)) {
			// called through its slot
			const auto type = functionType(m_.signatures.at(callee.signature));
			typeIndex(type);
			typeIndex(thunkType(type));
			usesTable_ = true;
			return NONE;
		}
		if (calleeImport_[index] != NONE) {
			return calleeImport_[index];
		}
		const auto type = functionType(m_.signatures.at(callee.signature));
		const auto description = interfaceOf(m_.signatures.at(callee.signature));
		if (process_ != nullptr) {
			calleeImport_[index] = importFromTable(calleeAddress(callee), type, description);
			return calleeImport_[index];
		}
		uint32_t function = NONE;
		switch (static_cast<CalleeKind>(callee.kind)) {
		case CalleeKind::External:
			function = importFunction(options_.importModule, pointerName(callee.target, "native function"),
			                          Import::Role::NativeFunction, type, description);
			break;
		case CalleeKind::Intrinsic: {
			const auto& extension = m_.extensions.at(callee.target);
			function = importFunction(options_.importModule, std::string(m_.name(extension.nameId)),
			                          Import::Role::Intrinsic, type, description);
			break;
		}
		case CalleeKind::Imported: {
			const auto& import = m_.imports.at(callee.target);
			function =
			    importFunction(std::string(m_.name(import.moduleNameId)), std::string(m_.name(import.functionNameId)),
			                   Import::Role::ModuleFunction, type, description);
			break;
		}
		default:
			broken("a callee of an unknown kind");
		}
		calleeImport_[index] = function;
		return function;
	}

	/// The entry of `KNOWN_INTRINSICS` for a callee, null for every other callee.
	const KnownIntrinsic* knownIntrinsic(const nir::CalleeRecord& callee) const {
		if (!options_.inlineIntrinsics || callee.kind != static_cast<uint8_t>(CalleeKind::Intrinsic)) {
			return nullptr;
		}
		std::string_view name = m_.name(m_.extensions.at(callee.target).nameId);
		if (!name.ends_with("@1")) {
			return nullptr; // a later version may mean something else
		}
		name.remove_suffix(2);
		const auto& signature = m_.signatures.at(callee.signature);
		for (const auto& known : KNOWN_INTRINSICS) {
			if (known.name != name) {
				continue;
			}
			bool same = signature.paramCount == known.paramCount && nir::typeOf(signature.result) == known.result;
			for (uint32_t p = 0; same && p < known.paramCount; ++p) {
				same = nir::typeOf(m_.paramType(signature, p)) == known.params[p];
			}
			return same ? &known : nullptr;
		}
		return nullptr;
	}

	/// What the instructions need of the module: imports, the stack, the table, the data.
	void scan() {
		calleeImport_.assign(m_.callees.size(), NONE);
		calleeInline_.assign(m_.callees.size(), nullptr);
		for (uint32_t c = 0; c < m_.callees.size(); ++c) {
			calleeInline_[c] = knownIntrinsic(m_.callees[c]);
		}
		calleeSlot_.assign(m_.callees.size(), NONE);
		bindingGlobal_.assign(m_.bindings.size(), NONE);
		pointerGlobal_.assign(m_.pointers.size(), NONE);
		// the globals of the linkage come first, so the others are numbered once it is known which there are
		std::vector<uint32_t> bindings, pointers;
		bool needsThrow = false, needsFmod = false;
		for (uint32_t f = 0; f < m_.functions.size(); ++f) {
			// the type section is written before the functions name their types
			typeIndex(functionType(m_.signatures.at(m_.functions[f].signature)));
			hasSlots_ = hasSlots_ || m_.functions[f].allocaCount != 0;
			usesStack_ = usesStack_ || m_.functions[f].allocaCount != 0;
			for (const auto& block : m_.functionBlocks(f)) {
				usesStack_ = usesStack_ || (block.flags & nir::BLOCK_LANDING_PAD) != 0;
			}
			for (const auto& inst : m_.functionInsts(f)) {
				if (VectorWriter::writes(inst.op) || VectorWriter::isVector(static_cast<TypeId>(inst.type))) {
					continue;
				}
				if (inst.op >= nir::FIRST_EXTENSION_OP || nir::isExtension(static_cast<TypeId>(inst.type))) {
					throw WasmError("extension", "the function '" + std::string(m_.name(m_.functions[f].nameId)) +
					                                 "' has an extension type or operation; legalize the module first");
				}
				switch (static_cast<N>(inst.op)) {
				case N::Call:
					if (calleeInline_[inst.a] == nullptr) {
						calleeFunction(inst.a);
					}
					break;
				case N::FuncAddr:
					if (process_ != nullptr) {
						break; // a constant
					}
					// the address of an intrinsic is the one of its import, also if its calls are instructions
					calleeFunction(inst.a);
					if (calleeSlot_[inst.a] == NONE) {
						calleeSlot_[inst.a] = static_cast<uint32_t>(elements_.size());
						elements_.push_back(inst.a);
					}
					usesTable_ = true;
					break;
				case N::CallIndirect:
					typeIndex(functionType(m_.signatures.at(inst.b)));
					usesTable_ = true;
					break;
				case N::Div:
				case N::Rem:
					if (nir::isFloat(static_cast<TypeId>(inst.type))) {
						needsFmod = needsFmod || static_cast<N>(inst.op) == N::Rem;
					} else {
						needsThrow = needsThrow || nir::isChecked(inst.flags);
					}
					break;
				case N::BindAddr:
					if (process_ == nullptr && std::find(bindings.begin(), bindings.end(), inst.a) == bindings.end()) {
						bindings.push_back(inst.a);
					}
					break;
				case N::PtrConst:
					if (process_ == nullptr && inst.a != NONE &&
					    std::find(pointers.begin(), pointers.end(), inst.a) == pointers.end()) {
						pointers.push_back(inst.a);
					}
					break;
				case N::DataAddr:
					usesData_ = process_ == nullptr;
					break;
				default:
					break;
				}
			}
		}
		if (process_ != nullptr) {
			throwArith_ = needsThrow ? importFromTable(process_->throwArith, FunctionType {}, "") : NONE;
			fmod_ = needsFmod ? importFromTable(process_->fmod,
			                                    FunctionType {{ValueType::F64, ValueType::F64}, ValueType::F64}, "")
			                  : NONE;
			needsThrow = needsFmod = false;
		}
		if (needsThrow) {
			throwArith_ = importFunction(options_.importModule, "nautilus_rt_throw_arith", Import::Role::Runtime,
			                             FunctionType {}, R"("params":[],"result":null)");
		}
		if (needsFmod) {
			fmod_ = importFunction(options_.importModule, "fmod", Import::Role::Runtime,
			                       FunctionType {{ValueType::F64, ValueType::F64}, ValueType::F64},
			                       R"("params":["f64","f64"],"result":"f64")");
		}
		if (options_.importMemory) {
			if (usesStack_) {
				stackPointer_ = importGlobal("__stack_pointer", Import::Role::Linkage, pointer_, true);
			}
			if (usesData_) {
				memoryBase_ = importGlobal("__memory_base", Import::Role::Linkage, pointer_, false);
			}
			if (!elements_.empty()) {
				// an index of the table, which has 32-bit indices in both modes
				tableBase_ = importGlobal("__table_base", Import::Role::Linkage, ValType::I32, false);
			}
		}
		// The address of a binding or of a named object is known to the host only: a global that it sets. It is
		// mutable, so that the host of a self-contained module can set it once the memory exists.
		for (const uint32_t b : bindings) {
			const auto& binding = m_.bindings.at(b);
			bindingGlobal_[b] = importGlobal(std::string(m_.name(binding.nameId)), Import::Role::Binding, pointer_,
			                                 true, binding.size, binding.align);
		}
		for (const uint32_t p : pointers) {
			pointerGlobal_[p] = importGlobal(pointerName(p, "traced address"), Import::Role::Address, pointer_, true);
		}
		for (const auto& data : m_.data) {
			dataAlign_ = std::max(dataAlign_, data.align);
		}
	}

	/// Where the stack and the data of a self-contained module are. The stack comes first and grows down, so that an
	/// overflow leaves the memory and traps instead of writing into the data.
	void layout() {
		if (options_.importMemory) {
			return;
		}
		stackTop_ = alignUp(options_.stackSize, 16);
		if (hasSlots_ && stackTop_ == 0) {
			unsupported("the module has stack slots, which need a stack (Options::stackSize is 0)");
		}
		dataBase_ = alignUp(std::max(stackTop_, FIRST_ADDRESS), dataAlign_);
		heapBase_ = alignUp(dataBase_ + (usesData_ ? m_.dataBytes.size() : 0), 16);
		if (!options_.memory64 && heapBase_ > 0xFFFF0000ull) {
			unsupported("the stack and the data do not fit into a 32-bit memory");
		}
		// the first global that the module defines, after the imported ones
		stackPointer_ = static_cast<uint32_t>(globalImports_.size());
	}

	uint32_t functionIndex(uint32_t function) const {
		return static_cast<uint32_t>(functionImports_.size()) + function;
	}

	uint32_t calleeIndex(uint32_t callee) const {
		const auto& record = m_.callees[callee];
		return record.kind == static_cast<uint8_t>(CalleeKind::Internal) ? functionIndex(record.target)
		                                                                 : calleeImport_[callee];
	}

	// ---- a function ------------------------------------------------------------------------------------------

	uint32_t f_ = 0;
	std::span<const nir::Inst> insts_;
	std::span<const nir::BlockRecord> blocks_;
	Bytes code_;                       ///< the instructions of the body
	Bytes function_;                   ///< locals and body, as the code section wants them
	uint32_t argCount_ = 0;            ///< the parameters in NIR
	std::vector<uint32_t> paramLocal_; ///< the first local of each
	uint32_t paramCount_ = 0;          ///< the locals of all of them
	std::vector<ValType> locals_;      ///< the locals after the parameters
	std::vector<uint32_t> useCount_, user_, local_, blockOf_, evalPosition_, writersBefore_;
	std::vector<uint8_t> inline_, forced_, depth_;
	std::vector<uint8_t> low_; ///< whether a 64-bit value is held as its lower 32 bits (`analyzeWidths`)
	uint32_t exnLocal_ = NONE, sp0Local_ = NONE, fpLocal_ = NONE, stateLocal_ = NONE;
	uint32_t scratch_ = NONE;
	std::vector<uint32_t> allocaOffset_;
	bool hasAllocas_ = false, hasPads_ = false;

	// control flow
	nir::BlockLists successors_, predecessors_;
	nir::ReversePostorder order_;
	nir::DominatorTree dominators_;
	std::vector<uint32_t> forwardIn_;
	std::vector<uint8_t> loopHeader_;
	std::vector<std::vector<uint32_t>> mergeChildren_; ///< per block, in reverse post-order
	bool dispatch_ = false;

	/// An open construct that a branch can name.
	struct Frame {
		enum Kind : uint8_t { Plain, Before, Loop } kind;
		uint32_t block;
	};
	std::vector<Frame> frames_;

	/// The structure is written by a loop over a stack of what is left to write, not by recursion: a function with
	/// ten thousand blocks in a row would nest that deep.
	struct Action {
		enum Kind : uint8_t { Tree, Body, Branch, End, Else } kind;
		uint32_t block = NONE;          ///< Tree, Body: the block; Branch: the source
		uint32_t from = NONE;           ///< Body: the first instruction to write
		bool checked = false;           ///< Body: the check of the division at `from` is written
		uint32_t target = NONE;         ///< Branch
		const uint32_t* args = nullptr; ///< Branch: the arguments of the edge
		uint32_t argc = 0;
	};
	std::vector<Action> actions_;

	VectorWriter vectors_;

	void op(uint8_t code) {
		code_.u8(code);
	}
	void localGet(uint32_t local) {
		op(op::LOCAL_GET);
		code_.u32(local);
	}
	void localSet(uint32_t local) {
		op(op::LOCAL_SET);
		code_.u32(local);
	}
	void localTee(uint32_t local) {
		op(op::LOCAL_TEE);
		code_.u32(local);
	}
	void globalGet(uint32_t global) {
		op(op::GLOBAL_GET);
		code_.u32(global);
	}
	void globalSet(uint32_t global) {
		op(op::GLOBAL_SET);
		code_.u32(global);
	}
	void i32Const(uint32_t bits) {
		op(op::I32_CONST);
		code_.s64(static_cast<int32_t>(bits));
	}
	void i64Const(uint64_t bits) {
		op(op::I64_CONST);
		code_.s64(static_cast<int64_t>(bits));
	}
	/// An address or an offset as an operand of arithmetic on what is a pointer in a signature.
	void addressConst(uint64_t address) {
		if (narrowPointer()) {
			i32Const(static_cast<uint32_t>(address));
		} else {
			i64Const(address);
		}
	}
	/// A pointer of a signature or a global, which is on the stack, as the value of a `ptr` or as the lower 32 bits
	/// of one.
	void addressToPointer(bool low) {
		if (narrowPointer() && !low) {
			op(op::I64_EXTEND_I32_U);
		} else if (!narrowPointer() && low) {
			op(op::I32_WRAP_I64);
		}
	}
	void pointerConst(uint64_t address, bool low) {
		if (low) {
			i32Const(static_cast<uint32_t>(address));
		} else {
			i64Const(address);
		}
	}
	/// An integer operation of the width of `type`.
	void intOp(ValType type, op::IntOp operation) {
		op(static_cast<uint8_t>((type == ValType::I64 ? op::I64_CLZ : op::I32_CLZ) + operation));
	}
	void floatOp(TypeId type, op::FloatOp operation) {
		op(static_cast<uint8_t>((type == TypeId::F64 ? op::F64_ABS : op::F32_ABS) + operation));
	}
	void mask(TypeId type) {
		if (isNarrow(type)) {
			i32Const(maskOf(type));
			op(op::I32_AND);
		}
	}
	void signExtend(TypeId type) {
		if (type == TypeId::I8) {
			op(op::I32_EXTEND8_S);
		} else if (type == TypeId::I16) {
			op(op::I32_EXTEND16_S);
		}
	}

	uint32_t newLocal(ValType type) {
		locals_.push_back(type);
		return paramCount_ + static_cast<uint32_t>(locals_.size() - 1);
	}
	uint32_t scratch() {
		if (scratch_ == NONE) {
			scratch_ = newLocal(ValType::I32);
		}
		return scratch_;
	}

	TypeId typeOfRef(nir::Ref r) const {
		return nir::isConstRef(r) ? static_cast<TypeId>(m_.consts.record(r).type) : static_cast<TypeId>(insts_[r].type);
	}

	static bool producesValue(const nir::Inst& inst) {
		if (static_cast<TypeId>(inst.type) == TypeId::Void) {
			return false;
		}
		switch (static_cast<N>(inst.op)) {
		case N::Store:
		case N::Br:
		case N::CondBr:
		case N::Ret:
		case N::Resume:
			return false;
		default:
			return true;
		}
	}

	bool isCheckedDivision(const nir::Inst& inst) const {
		const auto operation = static_cast<N>(inst.op);
		return (operation == N::Div || operation == N::Rem) && nir::isInteger(static_cast<TypeId>(inst.type)) &&
		       nir::isChecked(inst.flags);
	}

	/// The unwind entry of an instruction that may throw, NO_UNWIND for every other.
	uint32_t unwindOf(const nir::Inst& inst) const {
		switch (static_cast<N>(inst.op)) {
		case N::Call:
			if (calleeInline_[inst.a] != nullptr) {
				return nir::NO_UNWIND; // an instruction traps or returns
			}
			[[fallthrough]];
		case N::CallIndirect: {
			return nir::callList(m_.extra.data() + inst.c).unwind();
		}
		case N::Div:
		case N::Rem:
			return isCheckedDivision(inst) ? inst.c : nir::NO_UNWIND;
		default:
			return nir::NO_UNWIND;
		}
	}

	static bool isPad(uint32_t unwind) {
		return unwind != nir::NO_UNWIND && unwind != nir::NO_CLEANUP;
	}

	/// A call that is an instruction, null for every other instruction.
	const KnownIntrinsic* inlineOf(const nir::Inst& inst) const {
		return static_cast<N>(inst.op) == N::Call ? calleeInline_[inst.a] : nullptr;
	}

	/// A call that is an instruction on its operands alone.
	bool isPureInline(const nir::Inst& inst) const {
		const auto* known = inlineOf(inst);
		return known != nullptr && known->kind != Inline::MemoryCopy && known->kind != Inline::MemoryFill &&
		       known->kind != Inline::Nothing;
	}

	/// Whether the value of an instruction is the same wherever in its block it is computed.
	bool movable(const nir::Inst& inst) const {
		if (inst.op >= nir::FIRST_EXTENSION_OP || VectorWriter::isVector(static_cast<TypeId>(inst.type))) {
			return false;
		}
		switch (static_cast<N>(inst.op)) {
		case N::Call:
			return isPureInline(inst);
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::FNeg:
		case N::And:
		case N::Or:
		case N::Not:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
		case N::Shl:
		case N::Shr:
		case N::Cmp:
		case N::Select:
		case N::Cast:
		case N::Alloca:
		case N::FuncAddr:
		case N::BindAddr:
		case N::DataAddr:
		case N::PtrConst:
			return true;
		case N::Div:
		case N::Rem:
			return !isCheckedDivision(inst);
		default:
			return false;
		}
	}

	/// Whether an operation can give the lower 32 bits of its result without computing the others: `emitExpression`
	/// writes these for a value in `low_`.
	bool hasLowForm(const nir::Inst& inst) const {
		switch (static_cast<N>(inst.op)) {
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
		case N::Select:
		case N::Load:
		case N::Alloca:
		case N::FuncAddr:
		case N::BindAddr:
		case N::DataAddr:
		case N::PtrConst:
		case N::CallIndirect:
			return true;
		case N::Shl:
			// a longer shift leaves none of the lower bits
			return nir::isConstRef(inst.b) && m_.consts.record(inst.b).bits < 32;
		case N::Cast: {
			const auto kind = nir::castKind(inst.flags);
			return kind == nir::CastKind::PtrToInt || kind == nir::CastKind::IntToPtr || kind == nir::CastKind::Zext ||
			       kind == nir::CastKind::Sext;
		}
		case N::Call: {
			const auto* known = inlineOf(inst);
			return known == nullptr || known->kind == Inline::MemoryCopy || known->kind == Inline::MemoryFill;
		}
		default:
			return false;
		}
	}

	/// Calls `f` for each operand of which the instruction reads more than the lower 32 bits, given what `low_` says of
	/// its result. The arguments of an edge are not among them.
	template <class F>
	void forEachWideRef(uint32_t id, F&& f) const {
		const nir::Inst& inst = insts_[id];
		const bool low = low_[id] && hasLowForm(inst);
		auto address = [&](nir::Ref ref) {
			if (!narrowAddress()) {
				f(ref);
			}
		};
		auto pointer = [&](nir::Ref ref) {
			if (!narrowPointer()) {
				f(ref);
			}
		};
		if (VectorWriter::writes(inst.op)) {
			vectors_.forEachScalar(inst,
			                       [&](nir::Ref ref, bool isAddress, bool) { isAddress ? address(ref) : f(ref); });
			return;
		}
		switch (static_cast<N>(inst.op)) {
		case N::Br:
		case N::CondBr:
			return;
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
		case N::Shl:
		case N::Select:
			if (low) {
				return;
			}
			break;
		case N::Cast:
			if (low || nir::castKind(inst.flags) == nir::CastKind::Trunc) {
				return;
			}
			break;
		case N::Load:
			address(inst.a);
			return;
		case N::Store:
			address(inst.a);
			f(inst.b);
			return;
		case N::Ret:
			if (inst.a != NONE) {
				typeOfRef(inst.a) == TypeId::Ptr ? pointer(inst.a) : f(inst.a);
			}
			return;
		case N::Call:
		case N::CallIndirect: {
			const auto arguments = nir::callList(m_.extra.data() + inst.c).args();
			const auto* known = inlineOf(inst);
			if (known != nullptr && !hasLowForm(inst)) {
				break;
			}
			if (known != nullptr && !low) {
				f(arguments[0]); // the result
			}
			if (wideTable() && static_cast<N>(inst.op) == N::CallIndirect) {
				f(inst.a); // an index of the table
			}
			for (uint32_t i = 0; i < arguments.size(); ++i) {
				if (known != nullptr && (typeOfRef(arguments[i]) == TypeId::Ptr || i == 2)) {
					address(arguments[i]); // of a copy; its length is an address-sized integer
				} else if (typeOfRef(arguments[i]) == TypeId::Ptr) {
					pointer(arguments[i]);
				} else {
					f(arguments[i]);
				}
			}
			return; // (else a function address is an index of the table that has 32 bits)
		}
		default:
			break;
		}
		nir::forEachRef(inst, m_.extra.data(), nir::Level::SSA, [&](const nir::Ref& ref) { f(ref); });
	}

	/// Finds the 64-bit values of which only the lower 32 bits are read, as is the case for what becomes a 32-bit
	/// address. They are computed in `i32`: sums, products and shifts to the left have the same lower bits then. All
	/// are taken for such values first, and each use that needs more takes that back, also through the loops.
	void analyzeWidths() {
		const auto n = static_cast<uint32_t>(insts_.size());
		low_.assign(n, 0);
		std::vector<std::pair<uint32_t, nir::Ref>> edges; // the parameter of a block, and an argument for it
		auto addEdge = [&](uint32_t target, std::span<const uint32_t> arguments) {
			for (uint32_t i = 0; i < arguments.size(); ++i) {
				if (nir::isValueRef(arguments[i])) {
					edges.emplace_back(blocks_[target].first + i, arguments[i]);
				}
			}
		};
		for (uint32_t i = 0; i < n; ++i) {
			const auto& inst = insts_[i];
			const auto type = static_cast<TypeId>(inst.type);
			low_[i] = producesValue(inst) && (type == TypeId::I64 || type == TypeId::Ptr);
			if (static_cast<N>(inst.op) == N::Br) {
				const uint32_t* list = m_.extra.data() + inst.c;
				addEdge(inst.a, {list + 1, list[0]});
			} else if (static_cast<N>(inst.op) == N::CondBr) {
				const auto list = nir::condBrList(m_.extra.data() + inst.c);
				addEdge(inst.b, {list.trueArgs().data(), list.trueArgc()});
				addEdge(list.falseBlock(), {list.falseArgs().data(), list.falseArgc()});
			}
		}
		std::sort(edges.begin(), edges.end());
		// a parameter of the function has the type of the signature
		for (uint32_t p = 0; p < blocks_[0].argCount; ++p) {
			auto& low = low_[blocks_[0].first + p];
			low = low && narrowPointer() && static_cast<TypeId>(insts_[blocks_[0].first + p].type) == TypeId::Ptr;
		}

		std::vector<uint32_t> widened;
		auto widen = [&](nir::Ref ref) {
			if (nir::isValueRef(ref) && low_[ref]) {
				low_[ref] = 0;
				widened.push_back(ref);
			}
		};
		for (uint32_t i = 0; i < n; ++i) {
			forEachWideRef(i, widen);
		}
		while (!widened.empty()) {
			const uint32_t id = widened.back();
			widened.pop_back();
			forEachWideRef(id, widen);
			for (auto edge = std::lower_bound(edges.begin(), edges.end(), std::pair<uint32_t, nir::Ref> {id, 0});
			     edge != edges.end() && edge->first == id; ++edge) {
				widen(edge->second);
			}
		}
	}

	bool isVector(uint32_t id) const {
		return VectorWriter::isVector(static_cast<TypeId>(insts_[id].type));
	}
	/// The type of the local or of the stack entry that holds a value.
	ValType heldType(uint32_t id) const {
		return low_[id] ? ValType::I32 : valueType(static_cast<TypeId>(insts_[id].type));
	}

	/// Calls `f` for each value that the code of an instruction reads.
	template <class F>
	void forEachReadRef(const nir::Inst& inst, F&& f) const {
		if (const auto factors = vectors_.extendedFactors(inst)) {
			f(factors->a);
			f(factors->b);
			return;
		}
		nir::forEachRef(inst, m_.extra.data(), nir::Level::SSA, f);
	}

	/// Use counts, the values that stay on the operand stack, and the locals of the parameters.
	void analyze() {
		const auto n = static_cast<uint32_t>(insts_.size());
		useCount_.assign(n, 0);
		user_.assign(n, NONE);
		forced_.assign(n, 0);
		blockOf_.assign(n, NONE);
		writersBefore_.assign(n + 1, 0);
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			for (uint32_t k = 0; k < blocks_[b].count; ++k) {
				blockOf_[blocks_[b].first + k] = b;
			}
		}
		for (uint32_t i = 0; i < n; ++i) {
			const auto& inst = insts_[i];
			forEachReadRef(inst, [&](const nir::Ref& ref) {
				if (nir::isValueRef(ref)) {
					++useCount_[ref];
					user_[ref] = i;
				}
			});
			vectors_.forEachScalar(inst, [&](nir::Ref ref, bool, bool severalTimes) {
				if (nir::isValueRef(ref) && severalTimes) {
					forced_[ref] = 1;
				}
			});
			// the operands of a checked division are read by the check and by the division
			if (isCheckedDivision(inst)) {
				for (const nir::Ref ref : {inst.a, inst.b}) {
					if (nir::isValueRef(ref)) {
						forced_[ref] = 1;
					}
				}
			}
			// the destination of a copy or a fill is read twice: it is the result of the call as well
			if (const auto* known = inlineOf(inst);
			    known != nullptr && (known->kind == Inline::MemoryCopy || known->kind == Inline::MemoryFill)) {
				if (const nir::Ref destination = nir::callList(m_.extra.data() + inst.c).args()[0];
				    nir::isValueRef(destination)) {
					forced_[destination] = 1;
				}
			}
			const auto operation = static_cast<N>(inst.op);
			const bool writes = operation == N::Store || (operation == N::Call && !isPureInline(inst)) ||
			                    operation == N::CallIndirect || VectorWriter::writesMemory(inst.op);
			writersBefore_[i + 1] = writersBefore_[i] + (writes ? 1 : 0);
		}

		inline_.assign(n, 0);
		depth_.assign(n, 0);
		evalPosition_.assign(n, 0);
		for (const auto& block : blocks_) {
			const uint32_t end = block.first + block.count;
			for (uint32_t i = end; i-- > block.first + block.argCount;) {
				const auto& inst = insts_[i];
				evalPosition_[i] = i;
				if (!producesValue(inst) || useCount_[i] != 1 || forced_[i]) {
					continue;
				}
				const uint32_t user = user_[i];
				if (user <= i || user >= end || depth_[user] >= MAX_INLINE_DEPTH) {
					continue;
				}
				// a load moves to where its user is evaluated if nothing in between may write memory
				const bool load = static_cast<N>(inst.op) == N::Load;
				if (!movable(inst) && !(load && writersBefore_[evalPosition_[user]] == writersBefore_[i + 1])) {
					continue;
				}
				inline_[i] = 1;
				depth_[i] = depth_[user] + 1;
				evalPosition_[i] = evalPosition_[user];
			}
		}

		analyzeWidths();
		local_.assign(n, NONE);
		// a parameter is its local, except a `ptr` that arrives as a 32-bit address and is needed as 64 bits
		for (uint32_t p = 0; p < blocks_[0].argCount; ++p) {
			const uint32_t id = blocks_[0].first + p;
			if (static_cast<TypeId>(insts_[id].type) != TypeId::Ptr || !narrowPointer() || low_[id]) {
				local_[blocks_[0].first + p] = p;
			}
		}
	}

	/// The locals of the values that are not kept on the stack. Values that are never needed at the same time share
	/// one: engines keep the state of every local for every branch, which one local per value makes quadratic.
	///
	/// A value lives from its definition to its last use, with the blocks in reverse postorder. If a branch
	/// back leads to a block in between, it also lives up to that branch: the code from there on may need it again. As
	/// a definition dominates its uses and forward branches lead forward in the order, that covers every point at which
	/// the value is needed, whatever the structure of the loops is.
	void assignLocals() {
		const auto n = static_cast<uint32_t>(insts_.size());
		// an instruction reads at the even position and writes at the odd one after it
		std::vector<uint32_t> position(n, NONE);
		uint32_t next = 0;
		for (const uint32_t b : order_.blocks) {
			for (uint32_t k = 0; k < blocks_[b].count; ++k) {
				position[blocks_[b].first + k] = next;
				next += 2;
			}
		}
		// the start of each block that is branched back to, and the end of the last block that does it
		std::vector<std::pair<uint32_t, uint32_t>> backward;
		for (const uint32_t b : order_.blocks) {
			uint32_t end = 0;
			for (const uint32_t from : predecessors_[b]) {
				if (order_.index[from] != NONE && order_.index[from] >= order_.index[b]) {
					end = std::max(end, position[blocks_[from].first + blocks_[from].count - 1] + 1);
				}
			}
			if (end != 0) {
				backward.emplace_back(position[blocks_[b].first], end);
			}
		}

		std::vector<uint32_t> lastUse(n, 0);
		// a value and the block parameter that it is passed to: in the same local, nothing has to be copied
		std::vector<uint32_t> partner(n, NONE);
		auto passed = [&](uint32_t target, std::span<const uint32_t> arguments) {
			for (uint32_t i = 0; i < arguments.size(); ++i) {
				if (const uint32_t parameter = blocks_[target].first + i; nir::isValueRef(arguments[i])) {
					partner[parameter] = arguments[i];
					partner[arguments[i]] = parameter;
				}
			}
		};
		for (const uint32_t b : order_.blocks) {
			for (uint32_t i = blocks_[b].first + blocks_[b].argCount; i < blocks_[b].first + blocks_[b].count; ++i) {
				const auto& inst = insts_[i];
				// what is kept on the stack is computed where it is used
				const uint32_t use = position[inline_[i] ? evalPosition_[i] : i];
				forEachReadRef(inst, [&](const nir::Ref& ref) {
					if (nir::isValueRef(ref)) {
						lastUse[ref] = std::max(lastUse[ref], use);
					}
				});
				if (static_cast<N>(inst.op) == N::Br) {
					const uint32_t* list = m_.extra.data() + inst.c;
					passed(inst.a, {list + 1, list[0]});
				} else if (static_cast<N>(inst.op) == N::CondBr) {
					const auto list = nir::condBrList(m_.extra.data() + inst.c);
					passed(inst.b, {list.trueArgs().data(), list.trueArgc()});
					passed(list.falseBlock(), {list.falseArgs().data(), list.falseArgc()});
				}
			}
		}
		auto endOf = [&](uint32_t id, uint32_t start) {
			uint32_t end = std::max(lastUse[id], start);
			for (auto branch = std::upper_bound(backward.begin(), backward.end(), std::pair {start, NONE});
			     branch != backward.end() && branch->first <= end; ++branch) {
				end = std::max(end, branch->second);
			}
			return end;
		};

		struct Local {
			ValType type;
			bool free;
			uint32_t parts = 1; ///< a vector has several locals in a row

			bool holds(const Local& other) const {
				return type == other.type && parts == other.parts;
			}
		};
		std::vector<Local> locals; // the parameters, then the others
		// by type, those of vectors by the number of parts; may contain some that are in use again
		std::array<std::vector<uint32_t>, 7> freeLocals;
		auto freeOf = [&](const Local& local) -> std::vector<uint32_t>& {
			switch (local.type) {
			case ValType::I32:
				return freeLocals[0];
			case ValType::I64:
				return freeLocals[1];
			case ValType::F32:
				return freeLocals[2];
			case ValType::F64:
				return freeLocals[3];
			default:
				return freeLocals[3 + std::bit_width(local.parts)];
			}
		};
		auto localFor = [&](uint32_t id) {
			return isVector(id) ? Local {ValType::V128, true, vectors_.partsOf(id)} : Local {heldType(id), true};
		};
		using Use = std::pair<uint32_t, uint32_t>; // the end, and the local
		std::priority_queue<Use, std::vector<Use>, std::greater<>> used;
		for (uint32_t p = 0; p < argCount_; ++p) {
			const uint32_t id = blocks_[0].first + p;
			locals.push_back(localFor(id));
			locals.back().free = false;
			if (local_[id] == p) {
				used.emplace(endOf(id, 0), p);
			} // else its value is moved to another local at the entry
		}
		for (const uint32_t b : order_.blocks) {
			const auto& block = blocks_[b];
			for (uint32_t i = block.first; i < block.first + block.count; ++i) {
				const bool parameter = i - block.first < block.argCount;
				if (local_[i] != NONE || inline_[i] || !producesValue(insts_[i]) || (useCount_[i] == 0 && !parameter)) {
					continue;
				}
				// the parameters of a block are written together, before anything in it
				const uint32_t start = parameter ? position[block.first] : position[i] + 1;
				for (; !used.empty() && used.top().first < start; used.pop()) {
					const uint32_t local = used.top().second;
					locals[local].free = true;
					freeOf(locals[local]).push_back(local);
				}
				const Local wanted = localFor(i);
				auto& candidates = freeOf(wanted);
				uint32_t local = partner[i] == NONE ? NONE : local_[partner[i]];
				if (local != NONE && !(locals[local].free && locals[local].holds(wanted))) {
					local = NONE;
				}
				for (; local == NONE && !candidates.empty(); candidates.pop_back()) {
					if (locals[candidates.back()].free) {
						local = candidates.back();
					}
				}
				if (local == NONE) {
					local = static_cast<uint32_t>(locals.size());
					locals.push_back(wanted);
				}
				locals[local].free = false;
				local_[i] = local;
				used.emplace(endOf(i, start), local);
			}
		}

		// locals of one type are neighbours, so that their declaration is an entry for each
		std::vector<uint32_t> index(locals.size());
		std::copy(paramLocal_.begin(), paramLocal_.end(), index.begin());
		for (const ValType type : {ValType::I32, ValType::I64, ValType::F32, ValType::F64, ValType::V128}) {
			for (uint32_t local = argCount_; local < locals.size(); ++local) {
				if (locals[local].type == type) {
					index[local] = newLocal(type);
					for (uint32_t part = 1; part < locals[local].parts; ++part) {
						newLocal(type);
					}
				}
			}
		}
		for (auto& local : local_) {
			if (local != NONE) {
				local = index[local];
			}
		}
	}

	/// The control-flow graph with the unwind edges, its dominator tree, and what each block is in the structure.
	void analyzeControlFlow() {
		const auto n = static_cast<uint32_t>(blocks_.size());
		successors_.clear();
		for (uint32_t b = 0; b < n; ++b) {
			const auto& block = blocks_[b];
			// the pads first: a depth-first search then finishes them first, which puts them last in the order
			for (uint32_t i = block.first + block.argCount; i < block.first + block.count; ++i) {
				if (const uint32_t unwind = unwindOf(insts_[i]); isPad(unwind)) {
					successors_.items.push_back(unwind);
				}
			}
			const auto& terminator = insts_[block.first + block.count - 1];
			if (static_cast<N>(terminator.op) == N::Br) {
				successors_.items.push_back(terminator.a);
			} else if (static_cast<N>(terminator.op) == N::CondBr) {
				successors_.items.push_back(nir::condBrList(m_.extra.data() + terminator.c).falseBlock());
				successors_.items.push_back(terminator.b);
			}
			successors_.endList();
		}
		predecessors_.invert(n, successors_);
		order_.compute(n, successors_);
		dominators_.compute(order_, predecessors_);

		forwardIn_.assign(n, 0);
		loopHeader_.assign(n, 0);
		dispatch_ = false;
		for (const uint32_t b : order_.blocks) {
			for (const uint32_t to : successors_[b]) {
				if (order_.index[to] > order_.index[b]) {
					++forwardIn_[to];
				} else if (dominators_.dominates(to, b)) {
					loopHeader_[to] = 1;
				} else {
					dispatch_ = true; // a loop with two entries
				}
			}
		}
		mergeChildren_.assign(n, {});
		for (const uint32_t b : order_.blocks) {
			if (b != 0 && forwardIn_[b] > 1) {
				mergeChildren_[dominators_.idom(b)].push_back(b);
			}
		}
	}

	uint32_t depthTo(Frame::Kind kind, uint32_t block) const {
		for (size_t i = frames_.size(); i-- > 0;) {
			if (frames_[i].kind == kind && frames_[i].block == block) {
				return static_cast<uint32_t>(frames_.size() - 1 - i);
			}
		}
		broken("a branch to a block that is not in scope");
	}

	void open(uint8_t construct, Frame::Kind kind, uint32_t block) {
		op(construct);
		op(BLOCK_VOID);
		frames_.push_back({kind, block});
	}

	// ---- values ----------------------------------------------------------------------------------------------

	void emitConstant(nir::Ref ref) {
		const auto& record = m_.consts.record(ref);
		switch (static_cast<TypeId>(record.type)) {
		case TypeId::Bool:
		case TypeId::I8:
		case TypeId::I16:
		case TypeId::I32:
			i32Const(static_cast<uint32_t>(record.bits));
			return;
		case TypeId::I64:
			i64Const(record.bits);
			return;
		case TypeId::F32:
			// the bit pattern, so that NaN payloads and the sign of zero survive
			op(op::F32_CONST);
			code_.fixed32(static_cast<uint32_t>(record.bits));
			return;
		case TypeId::F64:
			op(op::F64_CONST);
			code_.fixed64(record.bits);
			return;
		default:
			throw WasmError("extension", "a constant of an extension type; legalize the module first");
		}
	}

	void emitHeld(uint32_t id) {
		if (inline_[id]) {
			emitExpression(id);
		} else {
			localGet(local_[id]);
		}
	}

	void emitValue(nir::Ref ref) {
		if (nir::isConstRef(ref)) {
			emitConstant(ref);
			return;
		}
		if (low_[ref]) {
			broken("a value of which a use needs more than the lower 32 bits that are there");
		}
		emitHeld(ref);
	}

	/// The lower 32 bits of a 64-bit value.
	void emitLow(nir::Ref ref) {
		if (nir::isConstRef(ref)) {
			i32Const(static_cast<uint32_t>(m_.consts.record(ref).bits));
			return;
		}
		emitHeld(ref);
		if (!low_[ref]) {
			op(op::I32_WRAP_I64);
		}
	}
	void emitValue(nir::Ref ref, bool low) {
		if (low) {
			emitLow(ref);
		} else {
			emitValue(ref);
		}
	}

	/// An integer operand as its signed value in an `i32` or `i64`.
	void emitSigned(nir::Ref ref) {
		emitValue(ref);
		signExtend(typeOfRef(ref));
	}

	/// A `ptr` as an address of the memory, or an `i64` as a size in it.
	void emitAddress(nir::Ref ref) {
		emitValue(ref, narrowAddress());
	}

	/// A shift amount: WebAssembly takes it modulo 32 or 64, a narrow type needs its own mask (D10).
	void emitShiftAmount(nir::Ref ref, TypeId type) {
		if (!isNarrow(type)) {
			emitValue(ref);
			return;
		}
		const uint32_t bits = nir::sizeOf(type) * 8;
		if (nir::isConstRef(ref)) {
			i32Const(static_cast<uint32_t>(m_.consts.record(ref).bits) & (bits - 1));
		} else {
			emitValue(ref);
			i32Const(bits - 1);
			op(op::I32_AND);
		}
	}

	void memarg(const nir::Inst& inst, TypeId type, bool low = false) {
		const uint32_t natural = nir::sizeOf(type);
		// the alignment is a hint, and may not exceed the size of the access; it is written as its logarithm
		code_.u32(static_cast<uint32_t>(
		    std::countr_zero(std::min(nir::alignmentOf(inst.flags, natural), low ? uint32_t {4} : natural))));
		code_.u32(0);
	}

	void emitArithmetic(const nir::Inst& inst, bool low) {
		const auto operation = static_cast<N>(inst.op);
		const auto type = static_cast<TypeId>(inst.type);
		if (nir::isFloat(type)) {
			emitValue(inst.a);
			emitValue(inst.b);
			floatOp(type, operation == N::Add ? op::FADD : operation == N::Sub ? op::FSUB : op::FMUL);
			return;
		}
		const auto binary = operation == N::Add ? op::ADD : operation == N::Sub ? op::SUB : op::MUL;
		// a `ptr` and its `i64` offset have the same width here, and the address wraps as in NIR
		const auto held = low ? ValType::I32 : valueType(type);
		emitValue(inst.a, low);
		if (operation == N::Mul && nir::isConstRef(inst.b)) {
			// the size of an element is mostly a power of two, and not every engine makes a shift of it
			const uint64_t bits = m_.consts.record(inst.b).bits;
			if (const uint64_t factor = low ? static_cast<uint32_t>(bits) : bits; std::has_single_bit(factor)) {
				const auto shift = static_cast<uint32_t>(std::countr_zero(factor));
				held == ValType::I64 ? i64Const(shift) : i32Const(shift);
				intOp(held, op::SHL);
				mask(type);
				return;
			}
		}
		emitValue(inst.b, low);
		intOp(held, binary);
		mask(type);
	}

	/// The division itself; the check of a checked one is written before it (`emitDivisionCheck`).
	void emitDivision(const nir::Inst& inst) {
		const auto type = static_cast<TypeId>(inst.type);
		const bool division = static_cast<N>(inst.op) == N::Div;
		if (nir::isFloat(type)) {
			if (division) {
				emitValue(inst.a);
				emitValue(inst.b);
				floatOp(type, op::FDIV);
				return;
			}
			// C's fmod is exact, so the remainder of two floats is that of their doubles
			emitValue(inst.a);
			if (type == TypeId::F32) {
				op(op::F64_PROMOTE_F32);
			}
			emitValue(inst.b);
			if (type == TypeId::F32) {
				op(op::F64_PROMOTE_F32);
			}
			op(op::CALL);
			code_.u32(fmod_);
			if (type == TypeId::F32) {
				op(op::F32_DEMOTE_F64);
			}
			return;
		}
		if (nir::hasUnsignedBit(inst.flags)) {
			// narrow operands have their upper bits clear, and so has what an unsigned division gives
			emitValue(inst.a);
			emitValue(inst.b);
			intOp(valueType(type), division ? op::DIV_U : op::REM_U);
			return;
		}
		emitSigned(inst.a);
		emitSigned(inst.b);
		intOp(valueType(type), division ? op::DIV_S : op::REM_S);
		mask(type);
	}

	/// Leaves 1 on the stack if the division would throw: the divisor is 0, or the minimum is divided by -1.
	void emitDivisionCheck(const nir::Inst& inst) {
		const auto type = static_cast<TypeId>(inst.type);
		const bool wide = type == TypeId::I64;
		emitValue(inst.b);
		op(wide ? op::I64_EQZ : op::I32_EQZ);
		if (nir::hasUnsignedBit(inst.flags)) {
			return;
		}
		const uint32_t bits = nir::sizeOf(type) * 8;
		emitValue(inst.a);
		if (wide) {
			i64Const(uint64_t {1} << 63);
			op(op::I64_EQ);
			emitValue(inst.b);
			i64Const(~uint64_t {0});
			op(op::I64_EQ);
		} else {
			// as the values are held: a narrow one with its upper bits clear
			i32Const(uint32_t {1} << (bits - 1));
			op(op::I32_EQ);
			emitValue(inst.b);
			i32Const(bits == 32 ? ~uint32_t {0} : (uint32_t {1} << bits) - 1);
			op(op::I32_EQ);
		}
		op(op::I32_AND);
		op(op::I32_OR);
	}

	void emitCompare(const nir::Inst& inst) {
		const uint32_t predicate = nir::cmpPredicate(inst.flags);
		if (predicate > 5) {
			broken("a compare with an invalid predicate");
		}
		const auto type = typeOfRef(inst.a);
		if (nir::isFloat(type)) {
			// C++'s comparisons are WebAssembly's: all false with a NaN but `ne`
			static constexpr uint8_t offsets[] = {0, 1, 2, 4, 3, 5}; // eq ne lt le gt ge -> eq ne lt gt le ge
			emitValue(inst.a);
			emitValue(inst.b);
			op(static_cast<uint8_t>((type == TypeId::F64 ? op::F64_EQ : op::F32_EQ) + offsets[predicate]));
			return;
		}
		// a pointer orders as unsigned (13 §5.4)
		const bool isUnsigned = nir::cmpIsUnsigned(inst.flags) || type == TypeId::Ptr;
		const bool ordered = nir::isOrder(predicate);
		if (ordered && !isUnsigned) {
			emitSigned(inst.a);
			emitSigned(inst.b);
		} else {
			emitValue(inst.a);
			emitValue(inst.b);
		}
		// eq ne, then lt gt le ge, each signed and unsigned
		static constexpr uint8_t offsets[] = {0, 1, 2, 6, 4, 8};
		const uint8_t base = valueType(type) == ValType::I64 ? op::I64_EQ : op::I32_EQ;
		op(static_cast<uint8_t>(base + offsets[predicate] + (ordered && isUnsigned ? 1 : 0)));
	}

	/// Floats are chosen as integers with the same bits: engines make a branch of a `select` of floats, and a
	/// conditional move of one of integers.
	void emitSelect(const nir::Inst& inst, bool low) {
		const auto type = static_cast<TypeId>(inst.type);
		if (!nir::isFloat(type)) {
			emitValue(inst.b, low);
			emitValue(inst.c, low);
			emitValue(inst.a);
			op(op::SELECT);
			return;
		}
		for (const nir::Ref ref : {inst.b, inst.c}) {
			if (!nir::isConstRef(ref)) {
				emitValue(ref);
				op(type == TypeId::F64 ? op::I64_REINTERPRET_F64 : op::I32_REINTERPRET_F32);
			} else if (type == TypeId::F64) {
				i64Const(m_.consts.record(ref).bits);
			} else {
				i32Const(static_cast<uint32_t>(m_.consts.record(ref).bits));
			}
		}
		emitValue(inst.a);
		op(op::SELECT);
		op(type == TypeId::F64 ? op::F64_REINTERPRET_I64 : op::F32_REINTERPRET_I32);
	}

	void emitCast(const nir::Inst& inst, bool low) {
		const auto kind = nir::castKind(inst.flags);
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		const bool fromWide = from == TypeId::I64;
		const bool toWide = to == TypeId::I64 && !low;
		switch (kind) {
		case nir::CastKind::Sext:
			if (from == TypeId::Bool) {
				// 0 or -1
				if (toWide) {
					i64Const(0);
					emitValue(inst.a);
					op(op::I64_EXTEND_I32_U);
					op(op::I64_SUB);
				} else {
					i32Const(0);
					emitValue(inst.a);
					op(op::I32_SUB);
					mask(to);
				}
				return;
			}
			emitSigned(inst.a);
			if (toWide) {
				op(op::I64_EXTEND_I32_S);
			} else {
				mask(to);
			}
			return;
		case nir::CastKind::Zext:
			emitValue(inst.a);
			if (toWide) {
				op(op::I64_EXTEND_I32_U);
			}
			return;
		case nir::CastKind::Trunc:
			emitValue(inst.a, fromWide);
			mask(to);
			return;
		case nir::CastKind::SiToFp:
			emitSigned(inst.a);
			op(to == TypeId::F32 ? (fromWide ? op::F32_CONVERT_I64_S : op::F32_CONVERT_I32_S)
			                     : (fromWide ? op::F64_CONVERT_I64_S : op::F64_CONVERT_I32_S));
			return;
		case nir::CastKind::UiToFp:
			emitValue(inst.a);
			op(to == TypeId::F32 ? (fromWide ? op::F32_CONVERT_I64_U : op::F32_CONVERT_I32_U)
			                     : (fromWide ? op::F64_CONVERT_I64_U : op::F64_CONVERT_I32_U));
			return;
		case nir::CastKind::FpToSi:
		case nir::CastKind::FpToUi: {
			// the saturating conversions are D11: NaN gives 0, a value out of range the nearest bound
			const bool isUnsigned = kind == nir::CastKind::FpToUi;
			emitValue(inst.a);
			op(op::PREFIX_FC);
			code_.u32((toWide ? 4u : 0u) + (from == TypeId::F64 ? 2u : 0u) + (isUnsigned ? 1u : 0u));
			if (!isNarrow(to)) {
				return;
			}
			// and the bounds of a narrow type, which the conversion to i32 does not know
			const uint32_t bits = nir::sizeOf(to) * 8;
			const uint32_t temporary = scratch();
			auto bound = [&](uint32_t limit, uint8_t keepIf) {
				localTee(temporary);
				i32Const(limit);
				localGet(temporary);
				i32Const(limit);
				op(keepIf);
				op(op::SELECT);
			};
			if (isUnsigned) {
				bound((uint32_t {1} << bits) - 1, op::I32_LT_U);
			} else {
				bound(~uint32_t {0} << (bits - 1), op::I32_GT_S);
				bound((uint32_t {1} << (bits - 1)) - 1, op::I32_LT_S);
				mask(to);
			}
			return;
		}
		case nir::CastKind::FpExt:
			emitValue(inst.a);
			op(op::F64_PROMOTE_F32);
			return;
		case nir::CastKind::FpTrunc:
			emitValue(inst.a);
			op(op::F32_DEMOTE_F64);
			return;
		case nir::CastKind::Bitcast:
			emitValue(inst.a);
			op(to == TypeId::F32   ? op::F32_REINTERPRET_I32
			   : to == TypeId::F64 ? op::F64_REINTERPRET_I64
			   : to == TypeId::I32 ? op::I32_REINTERPRET_F32
			                       : op::I64_REINTERPRET_F64);
			return;
		case nir::CastKind::PtrToInt:
		case nir::CastKind::IntToPtr:
			emitValue(inst.a, low); // the same bits
			return;
		}
		broken("a cast of an invalid kind");
	}

	void emitLoad(const nir::Inst& inst, bool low) {
		const auto type = static_cast<TypeId>(inst.type);
		emitAddress(inst.a);
		switch (type) {
		case TypeId::Bool:
		case TypeId::I8:
			op(op::I32_LOAD8_U);
			break;
		case TypeId::I16:
			op(op::I32_LOAD16_U);
			break;
		case TypeId::I32:
			op(op::I32_LOAD);
			break;
		case TypeId::I64:
		case TypeId::Ptr:
			op(low ? op::I32_LOAD : op::I64_LOAD); // the lower half is the first one
			break;
		case TypeId::F32:
			op(op::F32_LOAD);
			break;
		case TypeId::F64:
			op(op::F64_LOAD);
			break;
		default:
			throw WasmError("extension", "a load of an extension type; legalize the module first");
		}
		memarg(inst, type, low); // a pointer has the 8 bytes in memory that it has in NIR
	}

	void emitStore(const nir::Inst& inst) {
		const auto type = typeOfRef(inst.b);
		emitAddress(inst.a);
		emitValue(inst.b);
		switch (type) {
		case TypeId::Bool:
		case TypeId::I8:
			op(op::I32_STORE8);
			break;
		case TypeId::I16:
			op(op::I32_STORE16);
			break;
		case TypeId::I32:
			op(op::I32_STORE);
			break;
		case TypeId::Ptr:
		case TypeId::I64:
			op(op::I64_STORE);
			break;
		case TypeId::F32:
			op(op::F32_STORE);
			break;
		case TypeId::F64:
			op(op::F64_STORE);
			break;
		default:
			throw WasmError("extension", "a store of an extension type; legalize the module first");
		}
		memarg(inst, type);
	}

	/// A value as the signature passes it: a narrow integer extended as its type word says (13 §4.5.1), a `ptr` as
	/// an address.
	void emitAbiValue(nir::Ref ref, nir::TypeWord word) {
		if (VectorWriter::isVector(nir::typeOf(word))) {
			vectors_.push(ref);
			return;
		}
		if (nir::typeOf(word) == TypeId::Ptr) {
			emitValue(ref, narrowPointer());
			return;
		}
		emitValue(ref);
		if (nir::extKindOf(word) == nir::ExtKind::Sext) {
			signExtend(nir::typeOf(word));
		}
	}
	/// What a call left on the stack, as the lowering holds values.
	void fromAbi(nir::TypeWord word, bool low) {
		if (nir::typeOf(word) == TypeId::Ptr) {
			addressToPointer(low);
		} else if (low) {
			op(op::I32_WRAP_I64);
		} else {
			mask(nir::typeOf(word));
		}
	}

	/// A call of an intrinsic as the instruction that WebAssembly has for it.
	void emitInline(const nir::Inst& inst, const KnownIntrinsic& known, bool low) {
		const auto arguments = nir::callList(m_.extra.data() + inst.c).args();
		const ValType type = known.result == TypeId::Void ? ValType::I32 : valueType(known.result);
		switch (known.kind) {
		case Inline::MemoryCopy:
		case Inline::MemoryFill:
			emitValue(arguments[0], low); // the result
			emitAddress(arguments[0]);
			if (known.kind == Inline::MemoryCopy) {
				emitAddress(arguments[1]);
			} else {
				emitValue(arguments[1]); // the byte is the lowest of the `int`
			}
			emitAddress(arguments[2]);
			op(op::PREFIX_FC);
			if (known.kind == Inline::MemoryCopy) {
				code_.u32(op::FC_MEMORY_COPY);
				code_.u8(0);
			} else {
				code_.u32(op::FC_MEMORY_FILL);
			}
			code_.u8(0);
			return;
		case Inline::Float:
			for (uint32_t i = 0; i < known.paramCount; ++i) {
				emitValue(arguments[i]);
			}
			floatOp(known.result, static_cast<op::FloatOp>(known.operation));
			return;
		case Inline::CountLeadingZeros:
			emitValue(arguments[0]);
			intOp(type, op::CLZ);
			if (isNarrow(known.result)) {
				// without the zeros above the value
				i32Const(32 - nir::sizeOf(known.result) * 8);
				op(op::I32_SUB);
			}
			return;
		case Inline::CountTrailingZeros:
			emitValue(arguments[0]);
			if (isNarrow(known.result)) {
				// a bit above the value, so that the count of 0 is the width
				i32Const(uint32_t {1} << (nir::sizeOf(known.result) * 8));
				op(op::I32_OR);
			}
			intOp(type, op::CTZ);
			return;
		case Inline::Integer:
			for (uint32_t i = 0; i < known.paramCount; ++i) {
				emitValue(arguments[i]);
			}
			intOp(type, static_cast<op::IntOp>(known.operation));
			return;
		case Inline::Nothing:
			emitValue(arguments[0]);
			op(op::DROP);
			return;
		case Inline::None:
			break;
		}
		broken("an intrinsic without an instruction");
	}

	void callTable(const FunctionType& type) {
		op(op::CALL_INDIRECT);
		code_.u32(typeIndex(type));
		code_.u32(0);
	}
	/// The address that the slot of an import holds, as a pointer or as an index of the function table.
	void loadSlot(const HostProcess::ImportSlot& slot, bool asIndex) {
		pointerConst(addressOf(slot.cell), narrowAddress());
		op(asIndex && !wideTable() ? op::I32_LOAD : op::I64_LOAD);
		code_.u32(2);
		code_.u32(0);
	}

	/// The call with its arguments; the result is left as the lowering holds values.
	void emitCall(const nir::Inst& inst, bool low) {
		if (const auto* known = inlineOf(inst)) {
			emitInline(inst, *known, low);
			return;
		}
		const bool indirect = static_cast<N>(inst.op) == N::CallIndirect;
		const auto& signature = m_.signatures.at(indirect ? inst.b : m_.callees.at(inst.a).signature);
		const auto arguments = nir::callList(m_.extra.data() + inst.c).args();
		auto type = functionType(signature);
		HostProcess::ImportSlot slot;
		if (!indirect && process_ != nullptr && m_.callees[inst.a].kind == static_cast<uint8_t>(CalleeKind::Imported)) {
			slot = process_->import(m_.callees[inst.a].target);
			if (nir::callList(m_.extra.data() + inst.c).unwind() == nir::NO_UNWIND) {
				slot.thunk = nullptr;
			}
			if (slot.thunk != nullptr) {
				loadSlot(slot, false);
				type = thunkType(std::move(type));
			}
		}
		for (uint32_t i = 0; i < arguments.size(); ++i) {
			emitAbiValue(arguments[i], m_.paramType(signature, i));
		}
		if (indirect) {
			// a function address is an index of the table
			emitValue(inst.a, !wideTable());
			callTable(type);
		} else if (slot.cell != nullptr) {
			if (slot.thunk != nullptr) {
				pointerConst(addressOf(slot.thunk), !wideTable());
			} else {
				loadSlot(slot, true);
			}
			callTable(type);
		} else {
			op(op::CALL);
			code_.u32(calleeIndex(inst.a));
		}
		fromAbi(signature.result, low);
	}

	/// Leaves the value on the stack as `heldType` says.
	void emitExpression(uint32_t id) {
		const bool low = low_[id] && hasLowForm(insts_[id]);
		if (VectorWriter::writes(insts_[id].op)) {
			vectors_.write(id, NONE);
		} else {
			emitOperation(insts_[id], low);
		}
		if (low_[id] && !low) {
			op(op::I32_WRAP_I64);
		}
	}

	/// The value of an instruction, or its lower 32 bits if `low`, which `hasLowForm` allows.
	void emitOperation(const nir::Inst& inst, bool low) {
		const auto type = static_cast<TypeId>(inst.type);
		switch (static_cast<N>(inst.op)) {
		case N::Add:
		case N::Sub:
		case N::Mul:
			emitArithmetic(inst, low);
			return;
		case N::Div:
		case N::Rem:
			emitDivision(inst);
			return;
		case N::FNeg:
			emitValue(inst.a);
			floatOp(type, op::FNEG);
			return;
		case N::And:
		case N::Or:
			emitValue(inst.a);
			emitValue(inst.b);
			op(static_cast<N>(inst.op) == N::And ? op::I32_AND : op::I32_OR);
			return;
		case N::Not:
			emitValue(inst.a);
			op(op::I32_EQZ);
			return;
		case N::BAnd:
		case N::BOr:
		case N::BXor: {
			const auto operation = static_cast<N>(inst.op);
			emitValue(inst.a, low);
			emitValue(inst.b, low);
			intOp(low ? ValType::I32 : valueType(type), operation == N::BAnd  ? op::AND
			                                            : operation == N::BOr ? op::OR
			                                                                  : op::XOR);
			return;
		}
		case N::BNot:
			emitValue(inst.a, low);
			if (type == TypeId::I64 && !low) {
				i64Const(~uint64_t {0});
			} else {
				i32Const(isNarrow(type) ? maskOf(type) : ~uint32_t {0});
			}
			intOp(low ? ValType::I32 : valueType(type), op::XOR);
			return;
		case N::Shl:
			if (low) {
				emitLow(inst.a);
				emitLow(inst.b);
				intOp(ValType::I32, op::SHL);
				return;
			}
			emitValue(inst.a);
			emitShiftAmount(inst.b, type);
			intOp(valueType(type), op::SHL);
			mask(type);
			return;
		case N::Shr:
			if (nir::hasUnsignedBit(inst.flags)) {
				emitValue(inst.a);
				emitShiftAmount(inst.b, type);
				intOp(valueType(type), op::SHR_U);
			} else {
				emitSigned(inst.a);
				emitShiftAmount(inst.b, type);
				intOp(valueType(type), op::SHR_S);
				mask(type);
			}
			return;
		case N::Cmp:
			emitCompare(inst);
			return;
		case N::Select:
			emitSelect(inst, low);
			return;
		case N::Cast:
			emitCast(inst, low);
			return;
		case N::Load:
			emitLoad(inst, low);
			return;
		case N::Alloca:
			localGet(fpLocal_);
			if (allocaOffset_[inst.a] != 0) {
				addressConst(allocaOffset_[inst.a]);
				intOp(pointer_, op::ADD);
			}
			addressToPointer(low);
			return;
		case N::Call:
		case N::CallIndirect:
			emitCall(inst, low);
			return;
		case N::FuncAddr: {
			if (process_ != nullptr) {
				pointerConst(addressOf(calleeAddress(m_.callees.at(inst.a))), low);
				return;
			}
			const uint32_t slot = calleeSlot_[inst.a];
			if (tableBase_ != NONE) {
				globalGet(tableBase_);
				if (slot != 0) {
					i32Const(slot);
					op(op::I32_ADD);
				}
				if (!low) {
					op(op::I64_EXTEND_I32_U);
				}
			} else {
				pointerConst(1 + slot, low); // element 0 of the module's own table is the null function
			}
			return;
		}
		case N::BindAddr:
			if (process_ != nullptr) {
				pointerConst(addressOf(process_->binding(inst.a)), low);
				return;
			}
			globalGet(bindingGlobal_[inst.a]);
			addressToPointer(low);
			return;
		case N::DataAddr: {
			const uint64_t offset = m_.data.at(inst.a).byteOffset;
			if (process_ != nullptr) {
				pointerConst(addressOf(m_.dataBytes.data() + offset), low);
				return;
			}
			if (memoryBase_ != NONE) {
				globalGet(memoryBase_);
				if (offset != 0) {
					addressConst(offset);
					intOp(pointer_, op::ADD);
				}
				addressToPointer(low);
			} else {
				pointerConst(dataBase_ + offset, low);
			}
			return;
		}
		case N::PtrConst:
			if (inst.a == NONE) {
				pointerConst(0, low);
			} else if (process_ != nullptr) {
				pointerConst(addressOf(process_->pointer(inst.a)), low);
			} else {
				globalGet(pointerGlobal_[inst.a]);
				addressToPointer(low);
			}
			return;
		default:
			broken("an instruction that is not an operation of NIR 1.0 (opcode " + std::to_string(inst.op) + ")");
		}
	}

	/// An instruction that is not kept on the stack: its value goes to its local.
	void emitStatement(uint32_t id) {
		const nir::Inst& inst = insts_[id];
		if (static_cast<N>(inst.op) == N::Store) {
			emitStore(inst);
			return;
		}
		if (VectorWriter::writes(inst.op) && (isVector(id) || VectorWriter::writesMemory(inst.op))) {
			if (local_[id] != NONE || VectorWriter::writesMemory(inst.op)) {
				vectors_.write(id, local_[id]);
			}
			return;
		}
		const bool call = static_cast<N>(inst.op) == N::Call || static_cast<N>(inst.op) == N::CallIndirect;
		if (local_[id] != NONE) {
			emitExpression(id);
			localSet(local_[id]);
		} else if (call) {
			emitExpression(id);
			if (static_cast<TypeId>(inst.type) != TypeId::Void) {
				op(op::DROP);
			}
		}
		// anything else that nobody uses has no effect
	}

	// ---- exceptions and the stack pointer ----------------------------------------------------------------------

	void restoreStackPointer(uint32_t local) {
		localGet(local);
		globalSet(stackPointer_);
	}

	/// Opens `block (result exnref) try_table (catch_all_ref 0)`: what is written next runs guarded, and `closeGuard`
	/// leaves the caught exception on the stack behind the block.
	void openGuard() {
		op(op::BLOCK);
		op(static_cast<uint8_t>(ValType::ExnRef));
		op(op::TRY_TABLE);
		op(BLOCK_VOID);
		code_.u32(1);
		op(op::CATCH_ALL_REF);
		code_.u32(0);
	}
	/// `normal` is what the guarded code does when nothing was thrown: a branch out, or `unreachable`.
	template <class F>
	void closeGuard(F&& normal) {
		op(op::END);
		normal();
		op(op::END);
	}

	/// An exception that passes through a function with stack slots: the slots are given back, as the C ABI of
	/// WebAssembly leaves the stack pointer to whoever catches.
	void rethrowAfterRestore() {
		restoreStackPointer(sp0Local_);
		op(op::THROW_REF);
	}

	/// What a landing pad finds: the exception in its local, and the stack pointer of this frame.
	void enterPad() {
		localSet(exnLocal_);
		restoreStackPointer(hasAllocas_ ? fpLocal_ : sp0Local_);
	}

	// ---- structure -------------------------------------------------------------------------------------------

	void pushBody(uint32_t block, uint32_t from, bool checked = false) {
		Action action;
		action.kind = Action::Body;
		action.block = block;
		action.from = from;
		action.checked = checked;
		actions_.push_back(action);
	}
	void pushBranch(uint32_t source, uint32_t target, const uint32_t* args, uint32_t argc) {
		Action action;
		action.kind = Action::Branch;
		action.block = source;
		action.target = target;
		action.args = args;
		action.argc = argc;
		actions_.push_back(action);
	}
	void push(Action::Kind kind, uint32_t block = NONE) {
		Action action;
		action.kind = kind;
		action.block = block;
		actions_.push_back(action);
	}

	/// Whether an argument of an edge is somewhere else than in the local of the parameter.
	bool isCopied(uint32_t target, uint32_t i, nir::Ref arg) const {
		return !nir::isValueRef(arg) || inline_[arg] || local_[arg] != local_[blocks_[target].first + i];
	}
	bool copies(uint32_t target, const uint32_t* args, uint32_t argc) const {
		for (uint32_t i = 0; i < argc; ++i) {
			if (isCopied(target, i, args[i])) {
				return true;
			}
		}
		return false;
	}

	/// The arguments of an edge as a parallel copy into the parameters of the target: all are read, onto the stack,
	/// before any is written.
	void emitCopies(uint32_t target, const uint32_t* args, uint32_t argc) {
		for (uint32_t i = 0; i < argc; ++i) {
			const uint32_t parameter = blocks_[target].first + i;
			if (!isCopied(target, i, args[i])) {
				continue;
			}
			if (isVector(parameter)) {
				vectors_.pushFor(args[i], parameter);
			} else {
				emitValue(args[i], low_[parameter]);
			}
		}
		for (uint32_t i = argc; i-- > 0;) {
			const uint32_t parameter = blocks_[target].first + i;
			if (!isCopied(target, i, args[i])) {
				continue;
			}
			if (isVector(parameter)) {
				vectors_.set(local_[parameter], vectors_.partsOf(parameter));
			} else {
				localSet(local_[parameter]);
			}
		}
	}

	/// Whether the edge is nothing but a `br`, and to which label.
	bool isJump(uint32_t source, uint32_t target, const uint32_t* args, uint32_t argc) const {
		return !dispatch_ && !copies(target, args, argc) &&
		       (order_.index[target] <= order_.index[source] || forwardIn_[target] > 1);
	}
	uint32_t jumpDepth(uint32_t source, uint32_t target) const {
		return order_.index[target] <= order_.index[source] ? depthTo(Frame::Loop, target)
		                                                    : depthTo(Frame::Before, target);
	}

	void emitBranch(const Action& action) {
		emitCopies(action.target, action.args, action.argc);
		if (dispatch_) {
			i32Const(order_.index[action.target]);
			localSet(stateLocal_);
			op(op::BR);
			code_.u32(depthTo(Frame::Loop, NONE));
		} else if (order_.index[action.target] <= order_.index[action.block] || forwardIn_[action.target] > 1) {
			op(op::BR);
			code_.u32(jumpDepth(action.block, action.target));
		} else {
			push(Action::Tree, action.target); // the one edge to the block: it is written here
		}
	}

	void emitTree(uint32_t block) {
		if (loopHeader_[block]) {
			open(op::LOOP, Frame::Loop, block);
			push(Action::End);
		}
		// the block that follows the outermost scope is the last in reverse post-order: the ones before it branch
		// forward to it
		const auto& children = mergeChildren_[block];
		for (size_t i = children.size(); i-- > 0;) {
			open(op::BLOCK, Frame::Before, children[i]);
			push(Action::Tree, children[i]);
			push(Action::End);
		}
		pushBody(block, blocks_[block].first + blocks_[block].argCount);
	}

	/// A loop around a `br_table` over the blocks, for a function whose loops have several entries: every edge sets
	/// the number of its target and continues the loop.
	void emitDispatch() {
		const auto& blocks = order_.blocks;
		open(op::LOOP, Frame::Loop, NONE);
		push(Action::End);
		for (size_t i = blocks.size(); i-- > 0;) {
			open(op::BLOCK, Frame::Before, blocks[i]);
			pushBody(blocks[i], blocks_[blocks[i]].first + blocks_[blocks[i]].argCount);
			push(Action::End);
		}
		localGet(stateLocal_);
		op(op::BR_TABLE);
		code_.u32(blocks.size());
		for (uint32_t i = 0; i < blocks.size(); ++i) {
			code_.u32(i);
		}
		code_.u32(0);
	}

	void emitTerminator(uint32_t block, const nir::Inst& inst) {
		switch (static_cast<N>(inst.op)) {
		case N::Br: {
			const uint32_t* list = m_.extra.data() + inst.c;
			pushBranch(block, inst.a, list + 1, list[0]);
			return;
		}
		case N::CondBr: {
			const auto list = nir::condBrList(m_.extra.data() + inst.c);
			const uint32_t trueArgc = list.trueArgc();
			const uint32_t* trueArgs = list.trueArgs().data();
			const uint32_t falseBlock = list.falseBlock();
			const uint32_t falseArgc = list.falseArgc();
			const uint32_t* falseArgs = list.falseArgs().data();
			emitValue(inst.a);
			if (isJump(block, inst.b, trueArgs, trueArgc)) {
				op(op::BR_IF);
				code_.u32(jumpDepth(block, inst.b));
				pushBranch(block, falseBlock, falseArgs, falseArgc);
			} else if (isJump(block, falseBlock, falseArgs, falseArgc)) {
				op(op::I32_EQZ);
				op(op::BR_IF);
				code_.u32(jumpDepth(block, falseBlock));
				pushBranch(block, inst.b, trueArgs, trueArgc);
			} else {
				open(op::IF, Frame::Plain, NONE);
				push(Action::End);
				pushBranch(block, falseBlock, falseArgs, falseArgc);
				push(Action::Else);
				pushBranch(block, inst.b, trueArgs, trueArgc);
			}
			return;
		}
		case N::Ret:
			if (inst.a != NONE) {
				emitAbiValue(inst.a, m_.signatures[m_.functions[f_].signature].result);
			}
			if (hasAllocas_) {
				restoreStackPointer(sp0Local_);
			}
			op(op::RETURN);
			return;
		case N::Resume:
			if (hasAllocas_) {
				restoreStackPointer(sp0Local_);
			}
			localGet(exnLocal_);
			op(op::THROW_REF);
			return;
		default:
			broken("a block that does not end in a terminator");
		}
	}

	/// Writes the instructions of a block from `action.from` on. An instruction with a landing pad ends the run: the
	/// edge to the pad and the rest of the block are left on the stack of actions.
	void emitBody(const Action& action) {
		const auto& block = blocks_[action.block];
		const uint32_t last = block.first + block.count - 1;
		bool checked = action.checked;
		for (uint32_t i = action.from; i < last; ++i, checked = false) {
			if (inline_[i]) {
				continue;
			}
			const nir::Inst& inst = insts_[i];
			const uint32_t unwind = unwindOf(inst);
			// a guard is needed where an exception is caught, and where one passes the stack slots of the function
			const bool guarded = isPad(unwind) || (unwind == nir::NO_CLEANUP && hasAllocas_);
			if (isCheckedDivision(inst)) {
				if (!checked) {
					emitDivisionCheck(inst);
					open(op::IF, Frame::Plain, NONE);
					if (guarded) {
						openGuard();
					}
					op(op::CALL);
					code_.u32(throwArith_);
					if (guarded) {
						closeGuard([&] { op(op::UNREACHABLE); });
					} else {
						op(op::UNREACHABLE);
					}
					if (isPad(unwind)) {
						enterPad();
						pushBody(action.block, i, true);
						push(Action::End);
						pushBranch(action.block, unwind, nullptr, 0);
						return;
					}
					if (guarded) {
						rethrowAfterRestore();
					}
					op(op::END);
					frames_.pop_back();
				}
				emitStatement(i);
				continue;
			}
			if (!guarded) {
				emitStatement(i);
				continue;
			}
			// block           the rest of the block follows it
			//   block exnref  the exception follows it
			//     try_table   the call
			open(op::BLOCK, Frame::Plain, NONE);
			openGuard();
			emitStatement(i);
			closeGuard([&] {
				op(op::BR);
				code_.u32(1);
			});
			if (isPad(unwind)) {
				enterPad();
				pushBody(action.block, i + 1);
				push(Action::End);
				pushBranch(action.block, unwind, nullptr, 0);
				return;
			}
			rethrowAfterRestore();
			op(op::END);
			frames_.pop_back();
		}
		emitTerminator(action.block, insts_[last]);
	}

	void emitStructure() {
		frames_.clear();
		actions_.clear();
		if (dispatch_) {
			emitDispatch();
		} else {
			push(Action::Tree, 0);
		}
		while (!actions_.empty()) {
			const Action action = actions_.back();
			actions_.pop_back();
			switch (action.kind) {
			case Action::Tree:
				emitTree(action.block);
				break;
			case Action::Body:
				emitBody(action);
				break;
			case Action::Branch:
				emitBranch(action);
				break;
			case Action::End:
				op(op::END);
				frames_.pop_back();
				break;
			case Action::Else:
				op(op::ELSE);
				break;
			}
		}
	}

	void lowerFunction(uint32_t f) {
		f_ = f;
		insts_ = m_.functionInsts(f);
		blocks_ = m_.functionBlocks(f);
		const auto& record = m_.functions[f];
		const auto& signature = m_.signatures[record.signature];
		argCount_ = signature.paramCount;
		paramCount_ = 0;
		paramLocal_.clear();
		for (uint32_t p = 0; p < argCount_; ++p) {
			const auto type = nir::typeOf(m_.paramType(signature, p));
			paramLocal_.push_back(paramCount_);
			paramCount_ += VectorWriter::isVector(type) ? VectorWriter::partsOf(type) : 1;
		}
		locals_.clear();
		code_.clear();
		exnLocal_ = sp0Local_ = fpLocal_ = stateLocal_ = scratch_ = NONE;
		if (blocks_.empty() || blocks_[0].argCount != argCount_) {
			unsupported("a function whose entry block does not take its parameters");
		}

		vectors_.begin(insts_);
		analyze();
		analyzeControlFlow();
		assignLocals();
		hasAllocas_ = record.allocaCount != 0;
		hasPads_ = std::any_of(blocks_.begin(), blocks_.end(),
		                       [](const auto& block) { return (block.flags & nir::BLOCK_LANDING_PAD) != 0; });

		// a narrow parameter arrives extended as the signature says; inside, its upper bits are clear
		for (uint32_t p = 0; p < argCount_; ++p) {
			const auto type = nir::typeOf(m_.paramType(signature, p));
			if (isNarrow(type)) {
				localGet(paramLocal_[p]);
				mask(type);
				localSet(paramLocal_[p]);
			} else if (local_[blocks_[0].first + p] != paramLocal_[p]) {
				localGet(paramLocal_[p]);
				addressToPointer(false);
				localSet(local_[blocks_[0].first + p]);
			}
		}
		if (hasAllocas_ || hasPads_) {
			sp0Local_ = newLocal(pointer_);
			globalGet(stackPointer_);
			localSet(sp0Local_);
		}
		if (hasPads_) {
			exnLocal_ = newLocal(ValType::ExnRef);
		}
		if (hasAllocas_) {
			uint64_t size = 0, align = 16;
			allocaOffset_.clear();
			for (const auto& slot : m_.functionAllocas(f)) {
				const uint64_t slotAlign = std::max<uint32_t>(slot.align, 1);
				size = alignUp(size, slotAlign);
				allocaOffset_.push_back(static_cast<uint32_t>(size));
				size += slot.size;
				align = std::max(align, slotAlign);
			}
			if (size > 0x7FFFFFFFull) {
				unsupported("stack slots of more than 2 GiB in one function");
			}
			// the frame is below the stack pointer of the caller, at the alignment of its most aligned slot
			fpLocal_ = newLocal(pointer_);
			localGet(sp0Local_);
			addressConst(alignUp(size, align));
			intOp(pointer_, op::SUB);
			addressConst(~(align - 1));
			intOp(pointer_, op::AND);
			localTee(fpLocal_);
			globalSet(stackPointer_);
		}
		if (dispatch_) {
			stateLocal_ = newLocal(ValType::I32);
		}

		emitStructure();
		// every path has returned, thrown or branched; the validator does not know
		op(op::UNREACHABLE);
		op(op::END);

		function_.clear();
		Bytes declarations;
		uint32_t runs = 0;
		for (size_t i = 0; i < locals_.size();) {
			size_t end = i;
			while (end < locals_.size() && locals_[end] == locals_[i]) {
				++end;
			}
			declarations.u32(end - i);
			declarations.u8(static_cast<uint8_t>(locals_[i]));
			++runs;
			i = end;
		}
		function_.u32(runs);
		function_.append(declarations);
		function_.append(code_);
	}

	// ---- the binary ------------------------------------------------------------------------------------------

	void limits(Bytes& out, uint64_t minimum, bool wide) const {
		out.u8(wide ? 0x04 : 0x00);
		out.u32(minimum);
	}

	void constantExpression(Bytes& out, ValType type, uint64_t value) const {
		if (type == ValType::I64) {
			out.u8(op::I64_CONST);
			out.s64(static_cast<int64_t>(value));
		} else {
			out.u8(op::I32_CONST);
			out.s64(static_cast<int32_t>(static_cast<uint32_t>(value)));
		}
		out.u8(op::END);
	}

	/// What a host has to know of the module and cannot read from the binary, as JSON: the types of NIR, the objects
	/// that imported globals point to, and the size of the data and of the table. plugins/wasm/js reads it.
	std::string interfaceJson(bool hasData) const {
		std::string out = "{\"version\":1,\"memory64\":";
		out += options_.memory64 ? "true" : "false";
		out += ",\"importMemory\":";
		out += options_.importMemory ? "true" : "false";
		out += ",\"data\":{\"size\":" + std::to_string(hasData ? m_.dataBytes.size() : 0) +
		       ",\"align\":" + std::to_string(hasData ? dataAlign_ : 1) +
		       "},\"table\":" + std::to_string(elements_.size()) + ",\"exports\":[";
		bool first = true;
		for (const auto& function : m_.functions) {
			if (function.visibility == static_cast<uint8_t>(nir::Visibility::Exported)) {
				out += first ? "{" : ",{";
				first = false;
				out += "\"name\":" + jsonString(m_.name(function.nameId)) + "," +
				       interfaceOf(m_.signatures[function.signature]) + "}";
			}
		}
		out += "],\"functions\":[";
		for (size_t i = 0; i < functionImports_.size(); ++i) {
			const auto& import = functionImports_[i];
			const char* role = import.role == Import::Role::Intrinsic        ? "intrinsic"
			                   : import.role == Import::Role::ModuleFunction ? "module"
			                   : import.role == Import::Role::Runtime        ? "runtime"
			                                                                 : "native";
			out += i == 0 ? "{" : ",{";
			out += "\"module\":" + jsonString(import.module) + ",\"name\":" + jsonString(import.name) + ",\"role\":\"" +
			       role + "\"," + functionImportInterfaces_[i] + "}";
		}
		out += "],\"objects\":[";
		first = true;
		auto object = [&](std::string_view name, const std::string& description) {
			out += first ? "{" : ",{";
			first = false;
			out +=
			    "\"module\":" + jsonString(options_.importModule) + ",\"name\":" + jsonString(name) + description + "}";
		};
		for (uint32_t b = 0; b < m_.bindings.size(); ++b) {
			if (bindingGlobal_[b] != NONE) {
				const auto& binding = m_.bindings[b];
				object(m_.name(binding.nameId), ",\"role\":\"binding\",\"type\":" + jsonType(binding.type) +
				                                    ",\"size\":" + std::to_string(binding.size) +
				                                    ",\"align\":" + std::to_string(binding.align));
			}
		}
		for (uint32_t p = 0; p < m_.pointers.size(); ++p) {
			if (pointerGlobal_[p] != NONE) {
				object(m_.name(m_.pointers[p].nameId), ",\"role\":\"address\"");
			}
		}
		return out + "]}";
	}

	Module assemble(const Bytes& code) {
		Module result;
		const bool ownMemory = !options_.importMemory;
		const bool hasData = usesData_ && !m_.dataBytes.empty();
		const auto tableSize = static_cast<uint32_t>(elements_.size());
		Bytes out;
		out.append(reinterpret_cast<const uint8_t*>("\0asm\1\0\0\0"), 8);

		if (!ownMemory && process_ == nullptr) {
			// what a dynamic loader reserves before it instantiates the module (tool conventions, DynamicLinking.md)
			Bytes info;
			info.u32(hasData ? m_.dataBytes.size() : 0);
			info.u32(static_cast<uint32_t>(std::countr_zero(dataAlign_)));
			info.u32(tableSize);
			info.u32(0);
			Bytes section;
			section.name("dylink.0");
			section.u8(1); // WASM_DYLINK_MEM_INFO
			section.sized(info);
			out.section(Section::Custom, section);
		}

		Bytes types;
		types.u32(types_.size());
		for (const auto& type : types_) {
			types.u8(0x60);
			types.u32(type.params.size());
			for (const auto param : type.params) {
				types.u8(static_cast<uint8_t>(binaryType(param)));
			}
			types.u32(type.result ? 1 : 0);
			if (type.result) {
				types.u8(static_cast<uint8_t>(binaryType(*type.result)));
			}
		}
		if (!types_.empty()) {
			out.section(Section::Type, types);
		}

		auto linkage = [&](const char* name, Import::Kind kind) {
			Import import;
			import.module = options_.importModule;
			import.name = name;
			import.kind = kind;
			import.role = Import::Role::Linkage;
			result.imports.push_back(std::move(import));
		};
		Bytes imports;
		uint32_t importCount = 0;
		if (!ownMemory) {
			imports.name(options_.importModule);
			imports.name("memory");
			imports.u8(static_cast<uint8_t>(ExternKind::Memory));
			limits(imports, 0, options_.memory64);
			linkage("memory", Import::Kind::Memory);
			++importCount;
			if (usesTable_) {
				imports.name(options_.importModule);
				imports.name("__indirect_function_table");
				imports.u8(static_cast<uint8_t>(ExternKind::Table));
				imports.u8(static_cast<uint8_t>(ValType::FuncRef));
				limits(imports, 0, wideTable());
				linkage("__indirect_function_table", Import::Kind::Table);
				++importCount;
			}
		}
		for (const auto& import : globalImports_) {
			imports.name(import.module);
			imports.name(import.name);
			imports.u8(static_cast<uint8_t>(ExternKind::Global));
			imports.u8(static_cast<uint8_t>(binaryType(import.globalType)));
			imports.u8(import.mutableGlobal ? 1 : 0);
			result.imports.push_back(import);
			++importCount;
		}
		for (size_t i = 0; i < functionImports_.size(); ++i) {
			imports.name(functionImports_[i].module);
			imports.name(functionImports_[i].name);
			imports.u8(static_cast<uint8_t>(ExternKind::Function));
			imports.u32(functionImportTypes_[i]);
			result.imports.push_back(functionImports_[i]);
			++importCount;
		}
		if (importCount != 0) {
			Bytes section;
			section.u32(importCount);
			section.append(imports);
			out.section(Section::Import, section);
		}

		Bytes functions;
		functions.u32(m_.functions.size());
		for (const auto& function : m_.functions) {
			functions.u32(typeIndex(functionType(m_.signatures[function.signature])));
		}
		if (!m_.functions.empty()) {
			out.section(Section::Function, functions);
		}

		if (ownMemory) {
			if (usesTable_) {
				Bytes table;
				table.u32(1);
				table.u8(static_cast<uint8_t>(ValType::FuncRef));
				limits(table, 1 + tableSize, false);
				out.section(Section::Table, table);
			}
			Bytes memory;
			memory.u32(1);
			limits(memory, std::max<uint64_t>(1, alignUp(heapBase_, PAGE_BYTES) / PAGE_BYTES), options_.memory64);
			out.section(Section::Memory, memory);

			Bytes globals;
			globals.u32(2);
			globals.u8(static_cast<uint8_t>(address_)); // __stack_pointer
			globals.u8(1);
			constantExpression(globals, address_, stackTop_);
			globals.u8(static_cast<uint8_t>(address_)); // __heap_base
			globals.u8(0);
			constantExpression(globals, address_, heapBase_);
			out.section(Section::Global, globals);
		}

		Bytes exports;
		uint32_t exportCount = 0;
		auto exportOf = [&](std::string_view name, ExternKind kind, uint32_t index) {
			exports.name(name);
			exports.u8(static_cast<uint8_t>(kind));
			exports.u32(index);
			++exportCount;
		};
		for (uint32_t f = 0; f < m_.functions.size(); ++f) {
			const auto& function = m_.functions[f];
			if (process_ != nullptr) {
				// any function can be asked for by name, or have its address taken
				exportOf(std::to_string(f), ExternKind::Function, functionIndex(f));
				continue;
			}
			if (function.visibility != static_cast<uint8_t>(nir::Visibility::Exported)) {
				continue;
			}
			const auto name = m_.name(function.nameId);
			if (ownMemory && (name == "memory" || name == "__stack_pointer" || name == "__heap_base" ||
			                  name == "__indirect_function_table")) {
				unsupported("an exported function with the name '" + std::string(name) +
				            "', which a self-contained module exports itself");
			}
			exportOf(name, ExternKind::Function, functionIndex(f));
			result.exports.push_back({std::string(name), functionType(m_.signatures[function.signature])});
		}
		if (ownMemory) {
			exportOf("memory", ExternKind::Memory, 0);
			exportOf("__stack_pointer", ExternKind::Global, stackPointer_);
			exportOf("__heap_base", ExternKind::Global, stackPointer_ + 1);
			if (usesTable_) {
				exportOf("__indirect_function_table", ExternKind::Table, 0);
			}
		}
		if (exportCount != 0) {
			Bytes section;
			section.u32(exportCount);
			section.append(exports);
			out.section(Section::Export, section);
		}

		if (tableSize != 0) {
			Bytes elements;
			elements.u32(1);
			elements.u8(0); // active, table 0, function indices
			if (tableBase_ != NONE) {
				elements.u8(op::GLOBAL_GET);
				elements.u32(tableBase_);
				elements.u8(op::END);
			} else {
				constantExpression(elements, ValType::I32, 1);
			}
			elements.u32(tableSize);
			for (const uint32_t callee : elements_) {
				elements.u32(calleeIndex(callee));
			}
			out.section(Section::Element, elements);
		}

		out.section(Section::Code, code);

		if (hasData) {
			Bytes data;
			data.u32(1);
			data.u8(0); // active, memory 0
			if (memoryBase_ != NONE) {
				data.u8(op::GLOBAL_GET);
				data.u32(memoryBase_);
				data.u8(op::END);
			} else {
				constantExpression(data, address_, dataBase_);
			}
			data.u32(m_.dataBytes.size());
			data.append(reinterpret_cast<const uint8_t*>(m_.dataBytes.data()), m_.dataBytes.size());
			out.section(Section::Data, data);
		}

		if (options_.names) {
			Bytes names;
			names.name("name");
			if (m_.module.nameId != NONE) {
				Bytes moduleName;
				moduleName.name(m_.name(m_.module.nameId));
				names.u8(0);
				names.sized(moduleName);
			}
			Bytes functionNames;
			functionNames.u32(functionImports_.size() + m_.functions.size());
			for (uint32_t i = 0; i < functionImports_.size(); ++i) {
				functionNames.u32(i);
				functionNames.name(functionImports_[i].name);
			}
			for (uint32_t f = 0; f < m_.functions.size(); ++f) {
				functionNames.u32(functionIndex(f));
				functionNames.name(m_.name(m_.functions[f].nameId));
			}
			names.u8(1);
			names.sized(functionNames);
			out.section(Section::Custom, names);
		}

		if (options_.interfaceSection) {
			Bytes section;
			section.name("nautilus");
			const auto json = interfaceJson(hasData);
			section.append(reinterpret_cast<const uint8_t*>(json.data()), json.size());
			out.section(Section::Custom, section);
		}

		result.bytes = std::move(out.data());
		result.dataSize = hasData ? m_.dataBytes.size() : 0;
		result.dataAlign = hasData ? dataAlign_ : 1;
		result.tableSize = tableSize;
		result.heapBase = ownMemory ? heapBase_ : 0;
		return result;
	}
};

} // namespace

Module lower(const nir::Module& module, const Options& options, const HostProcess* process) {
	return Lowering(module, options, process).run();
}

} // namespace nautilus::wasm::detail
