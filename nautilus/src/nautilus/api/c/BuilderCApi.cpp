#include "nautilus/api/c/CApiInternal.hpp"
#include "nautilus/api/c/CallAdapters.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Records.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <span>

using namespace nautilus::capi;
using nautilus::Type;
using nautilus::tracing::Op;
using nautilus::tracing::TypedValueRef;
using nautilus::tracing::nirtrace::NativeSymbol;
using Function = NautilusOpaqueFunction;
using Scope = Function::Scope;

namespace {

constexpr NautilusValue INVALID_VALUE {0, 0};

/// The tracer's type of a type of the API, which must be a valid one.
bool isInteger(NautilusType type) {
	return type >= NAUTILUS_TYPE_I8 && type <= NAUTILUS_TYPE_U64;
}
bool isFloat(NautilusType type) {
	return type == NAUTILUS_TYPE_F32 || type == NAUTILUS_TYPE_F64;
}

[[noreturn]] void failTypes(std::string message) {
	throw ApiError(NAUTILUS_ERROR_TYPE_MISMATCH, std::move(message));
}
void requireType(bool condition, const char* message) {
	check(condition, NAUTILUS_ERROR_TYPE_MISMATCH, message);
}
/// The type of a value that calls and casts take as well: one of the core.
void requireCoreType(NautilusType type) {
	require(isType(type) && type != NAUTILUS_TYPE_VOID, "not the type of a value");
}
/// The type of a value: one of the core or of a plugin.
void requireValueType(NautilusType type) {
	require((isType(type) && type != NAUTILUS_TYPE_VOID) || extensionInfo(type) != nullptr, "not the type of a value");
}
/// The type of the registry that @p type is; it does not tell signed integers from unsigned ones.
nautilus::nir::TypeId typeIdOf(NautilusType type) {
	return nautilus::nir::typeOf(nautilus::engine::details::signatureWord(internalType(type)));
}

/// Runs the builder call @p body on @p function. Its first failure marks the function; the calls after that return
/// @p failure without doing anything.
template <typename R, typename F>
R building(NautilusFunctionRef function, R failure, F&& body) noexcept {
	if (function == nullptr) {
		setError(NAUTILUS_ERROR_INVALID_ARGUMENT, "function is NULL");
		return failure;
	}
	if (function->status != NAUTILUS_OK) {
		return failure;
	}
	if (function->finished) {
		// the function itself is complete and stays usable
		setError(NAUTILUS_ERROR_INVALID_STATE, "the function is finished");
		return failure;
	}
	bool ok = false;
	R result = guarded(failure, [&] {
		R value = body(*function);
		ok = true;
		return value;
	});
	if (!ok) {
		function->status = lastErrorStatus();
		try {
			function->message = "function '" + function->name + "': " + lastErrorMessage();
		} catch (...) {
			function->message.clear();
		}
	}
	return result;
}

template <typename F>
NautilusValue buildValue(NautilusFunctionRef function, F&& body) noexcept {
	return building(function, INVALID_VALUE, body);
}

template <typename F>
NautilusStatus buildStatus(NautilusFunctionRef function, F&& body) noexcept {
	const bool ok = building(function, false, [&](Function& f) {
		body(f);
		return true;
	});
	if (ok) {
		return NAUTILUS_OK;
	}
	return function != nullptr && function->status != NAUTILUS_OK ? function->status : lastErrorStatus();
}

NautilusValue define(Function& f, NautilusType type, const TypedValueRef& ref, bool variable = false) {
	const auto depth = static_cast<uint32_t>(f.scopes.size() - 1);
	f.values.push_back({ref.ref, type, variable, depth, f.scopes.back().serial});
	return {static_cast<uint32_t>(f.values.size() - 1), f.serial};
}

const Function::Value& lookup(const Function& f, NautilusValue value) {
	require(nautilus_value_is_valid(value), "the value is invalid");
	check(value.function == f.serial && value.id < f.values.size(), NAUTILUS_ERROR_STALE_HANDLE,
	      "the value belongs to another function");
	const auto& found = f.values[value.id];
	check(found.depth < f.scopes.size() && f.scopes[found.depth].serial == found.scopeSerial,
	      NAUTILUS_ERROR_STALE_HANDLE,
	      "the value was made in a construct that is closed; carry it out through a variable made outside of it");
	return found;
}

TypedValueRef refOf(const Function::Value& value) {
	return {value.ref, internalType(value.type)};
}

const Function::Value& lookupBool(const Function& f, NautilusValue value) {
	const auto& found = lookup(f, value);
	requireType(found.type == NAUTILUS_TYPE_BOOL, "a condition must be a bool");
	return found;
}

const Function::Value& lookupPointer(const Function& f, NautilusValue value) {
	const auto& found = lookup(f, value);
	requireType(found.type == NAUTILUS_TYPE_PTR, "an address must be a pointer");
	return found;
}

/// Two operands, which must have the same type.
std::pair<const Function::Value&, const Function::Value&> lookupPair(const Function& f, NautilusValue left,
                                                                     NautilusValue right) {
	const auto& a = lookup(f, left);
	const auto& b = lookup(f, right);
	if (a.type != b.type) {
		failTypes(std::string("the operands have different types: ") + nameOf(a.type) + " and " + nameOf(b.type));
	}
	requireType(a.type != NAUTILUS_TYPE_VOID, "the operand has no value");
	return {a, b};
}

TypedValueRef constant(Function& f, NautilusType type, int64_t value) {
	auto& ops = f.recorder->operations();
	switch (type) {
	case NAUTILUS_TYPE_I8:
		return ops.traceConstant(Type::i8, static_cast<int8_t>(value));
	case NAUTILUS_TYPE_I16:
		return ops.traceConstant(Type::i16, static_cast<int16_t>(value));
	case NAUTILUS_TYPE_I32:
		return ops.traceConstant(Type::i32, static_cast<int32_t>(value));
	case NAUTILUS_TYPE_I64:
		return ops.traceConstant(Type::i64, value);
	case NAUTILUS_TYPE_U8:
		return ops.traceConstant(Type::ui8, static_cast<uint8_t>(value));
	case NAUTILUS_TYPE_U16:
		return ops.traceConstant(Type::ui16, static_cast<uint16_t>(value));
	case NAUTILUS_TYPE_U32:
		return ops.traceConstant(Type::ui32, static_cast<uint32_t>(value));
	default:
		return ops.traceConstant(Type::ui64, static_cast<uint64_t>(value));
	}
}

TypedValueRef binary(Function& f, Op op, const Function::Value& a, const Function::Value& b) {
	return f.recorder->operations().traceBinaryOp(op, internalType(a.type), refOf(a), refOf(b));
}

/// Checks the operands and the result of an operation of a plugin: what the verifier would find, but without the place.
void checkTypes(std::span<const nautilus::nir::TypeId> expected, std::span<const TypedValueRef> inputs,
                nautilus::nir::TypeId produced, NautilusType result) {
	require(inputs.size() == expected.size(), "the operation has another number of operands");
	const auto name = [](nautilus::nir::TypeId type) {
		return nameOf(typeOf(nautilus::nir::makeTypeWord(type)));
	};
	for (size_t i = 0; i < inputs.size(); ++i) {
		if (nautilus::nir::typeOf(nautilus::engine::details::signatureWord(inputs[i].type)) != expected[i]) {
			failTypes("operand " + std::to_string(i) + " must be a " + name(expected[i]));
		}
	}
	if (typeIdOf(result) != produced) {
		failTypes(std::string("the result is a ") + name(produced));
	}
}

std::vector<TypedValueRef> argumentsOf(const Function& f, const NautilusValue* args, size_t count,
                                       const std::vector<NautilusType>* parameters, bool anyType = false) {
	require(args != nullptr || count == 0, "args is NULL");
	require(parameters == nullptr || parameters->size() == count, "the call has the wrong number of arguments");
	std::vector<TypedValueRef> result;
	result.reserve(count);
	for (size_t i = 0; i < count; ++i) {
		const auto& argument = lookup(f, args[i]);
		if (parameters != nullptr && (*parameters)[i] != argument.type) {
			failTypes("argument " + std::to_string(i) + " is a " + nameOf(argument.type) + ", the parameter a " +
			          nameOf((*parameters)[i]));
		}
		requireType(argument.type != NAUTILUS_TYPE_VOID, "an argument has no value");
		if (!anyType && !isType(argument.type)) {
			failTypes(std::string("a value of the type ") + nameOf(argument.type) +
			          " cannot be passed to a function; store it and pass its address");
		}
		result.push_back(refOf(argument));
	}
	return result;
}

/// A name that is written into the module.
std::string nonEmpty(NautilusStringRef name, const char* message) {
	auto result = std::string(view(name));
	require(!result.empty(), message);
	return result;
}

NautilusValue callNative(Function& f, const NativeSymbol& target, const std::optional<NativeSymbol>& captureThunk,
                         NautilusType result, const NautilusValue* args, size_t count) {
	require(isType(result), "the result type is not a type");
	const auto arguments = argumentsOf(f, args, count, nullptr);
	return define(f, result,
	              f.module->recorder->callNative(*f.recorder, target, captureThunk, internalType(result), arguments));
}

double requireProbability(double probability) {
	// written so that NaN fails
	require(probability >= 0.0 && probability <= 1.0, "a probability is a number from 0 to 1");
	return probability;
}

nautilus::FunctionAttributes attributesOf(NautilusGuarantees guarantees) {
	constexpr uint32_t MEMORY = NAUTILUS_GUARANTEE_PURE | NAUTILUS_GUARANTEE_READ_ONLY | NAUTILUS_GUARANTEE_WRITE_ONLY;
	require((guarantees & ~(MEMORY | NAUTILUS_GUARANTEE_ARGUMENT_MEMORY_ONLY)) == 0, "unknown guarantee");
	require(std::popcount(guarantees & MEMORY) <= 1, "at most one of PURE, READ_ONLY and WRITE_ONLY can be guaranteed");
	nautilus::FunctionAttributes attributes;
	attributes.noUnwind = true;
	attributes.declared = guarantees != 0;
	attributes.argMemOnly = (guarantees & NAUTILUS_GUARANTEE_ARGUMENT_MEMORY_ONLY) != 0;
	attributes.willReturn = (guarantees & (NAUTILUS_GUARANTEE_PURE | NAUTILUS_GUARANTEE_READ_ONLY)) != 0;
	if ((guarantees & NAUTILUS_GUARANTEE_PURE) != 0) {
		attributes.modRefInfo = nautilus::ModRefInfo::NoModRef;
	} else if ((guarantees & NAUTILUS_GUARANTEE_READ_ONLY) != 0) {
		attributes.modRefInfo = nautilus::ModRefInfo::Ref;
	} else if ((guarantees & NAUTILUS_GUARANTEE_WRITE_ONLY) != 0) {
		attributes.modRefInfo = nautilus::ModRefInfo::Mod;
	}
	return attributes;
}

// ---- scopes ------------------------------------------------------------------------------------------------------

void openScope(Function& f, Scope::Kind kind) {
	f.scopes.push_back({kind, f.nextScopeSerial++});
}

void requireScope(const Function& f, Scope::Kind kind, const char* message) {
	check(f.scopes.back().kind == kind, NAUTILUS_ERROR_INVALID_STATE, message);
}

/// `break` and `continue` leave the innermost loop, whose body they must be in.
void requireLoopBody(const Function& f) {
	const auto loop = std::find_if(f.scopes.rbegin(), f.scopes.rend(), [](const Scope& scope) {
		return scope.kind != Scope::Kind::Then && scope.kind != Scope::Kind::Else;
	});
	check(loop->kind == Scope::Kind::LoopBody || loop->kind == Scope::Kind::ForBody, NAUTILUS_ERROR_INVALID_STATE,
	      "break and continue are valid in the body of a loop only");
}

// ---- the adapters of nautilus_executable_call --------------------------------------------------------------------

/// The address of the value of argument @p index.
TypedValueRef scalarAddress(nautilus::tracing::TracingInterface& ops, const TypedValueRef& scalars, size_t index) {
	const auto offset = static_cast<int64_t>(index * sizeof(NautilusScalar) + offsetof(NautilusScalar, as));
	const TypedValueRef bytes = ops.traceConstant(Type::i64, offset);
	return ops.traceBinaryOp(Op::ADD, Type::ptr, scalars, bytes);
}

/// Records `void adapter(const NautilusScalar* arguments, void* result)`, which calls the exported function @p f: a
/// call with a signature that is known when Nautilus is compiled, whatever the signature of @p f is.
std::string recordAdapter(NautilusOpaqueModule& module, const Function& f) {
	auto name = f.name + ADAPTER_SUFFIX;
	while (!module.names.insert(name).second) {
		name += "$";
	}
	const Type parameters[] = {Type::ptr, Type::ptr};
	auto& adapter = module.recorder->addFunction(name, parameters, true);
	auto& ops = adapter.operations();
	std::vector<TypedValueRef> arguments;
	for (size_t i = 0; i < f.parameters.size(); ++i) {
		const auto address = scalarAddress(ops, adapter.parameter(0), i);
		arguments.push_back(ops.traceUnaryOp(Op::LOAD, internalType(f.parameters[i]), address));
	}
	const auto result = module.recorder->call(adapter, *f.recorder, internalType(f.result), arguments);
	if (f.result != NAUTILUS_TYPE_VOID) {
		ops.traceBinaryOp(Op::STORE, Type::v, adapter.parameter(1), result);
	}
	adapter.ret({0, Type::v});
	return name;
}

/// Lists @p function of module @p module as an import, once. A call that may throw goes through the thunks of the
/// import, which need its signature when Nautilus is compiled.
void declareImport(NautilusOpaqueModule& module, const std::string& moduleName, const std::string& function,
                   Type result, const std::vector<TypedValueRef>& arguments, bool noThrow, bool adapter) {
	nautilus::engine::details::ImportDeclaration declaration;
	declaration.module = moduleName;
	declaration.function = function;
	declaration.signature.push_back(nautilus::engine::details::signatureWord(result));
	for (const auto& argument : arguments) {
		declaration.signature.push_back(nautilus::engine::details::signatureWord(argument.type));
	}
	declaration.attributes.noUnwind = noThrow;
	if (adapter) {
		setAdapterThunks(declaration);
	}
	const auto known = std::find_if(module.imports.begin(), module.imports.end(), [&](const auto& other) {
		return other.module == moduleName && other.function == function;
	});
	if (known == module.imports.end()) {
		module.imports.push_back(std::move(declaration));
		return;
	}
	requireType(known->signature == declaration.signature, "the function is imported with another signature before");
	require(known->attributes.noUnwind == noThrow, "the function is imported with another kind before");
}

/// Calls a function of another module that may throw through its adapter, whose signature the thunks can have.
TypedValueRef callThroughAdapter(Function& f, const std::string& moduleName, const std::string& function, Type result,
                                 const std::vector<TypedValueRef>& arguments) {
	auto& ops = f.recorder->operations();
	auto& recorder = *f.module->recorder;
	const auto size = std::max<size_t>(arguments.size(), 1) * sizeof(NautilusScalar);
	const TypedValueRef scalars = ops.traceAlloca(size, alignof(NautilusScalar));
	const TypedValueRef slot = ops.traceAlloca(sizeof(uint64_t), alignof(uint64_t));
	for (size_t i = 0; i < arguments.size(); ++i) {
		ops.traceBinaryOp(Op::STORE, Type::v, scalarAddress(ops, scalars, i), arguments[i]);
	}
	const std::vector<TypedValueRef> adapterArguments {scalars, slot};
	const auto adapter = function + ADAPTER_SUFFIX;
	declareImport(*f.module, moduleName, adapter, Type::v, adapterArguments, false, true);
	// the adapter has the same signature for every function, so the function itself is imported for the check of its
	// own
	recorder.requireImport(*f.recorder, moduleName, function, result, arguments);
	recorder.callImported(*f.recorder, moduleName, adapter, Type::v, adapterArguments, false);
	return result == Type::v ? TypedValueRef {0, Type::v} : TypedValueRef {ops.traceUnaryOp(Op::LOAD, result, slot)};
}

} // namespace

std::shared_ptr<const SealedModule> nautilus::capi::seal(NautilusModuleRef module) {
	if (module->sealed) {
		return module->sealed;
	}
	for (const auto& f : module->functions) {
		if (!f.finished) {
			throw ApiError(NAUTILUS_ERROR_INVALID_STATE, "the function '" + f.name + "' is not finished");
		}
		if (f.status != NAUTILUS_OK) {
			throw ApiError(f.status, f.message);
		}
	}
	check(!module->functions.empty(), NAUTILUS_ERROR_INVALID_STATE, "the module has no functions");
	check(!module->closed, NAUTILUS_ERROR_INVALID_STATE, "the module could not be written out before");
	module->closed = true;
	auto sealed = std::make_shared<SealedModule>();
	for (const auto& f : module->functions) {
		if (f.exported) {
			sealed->functions.emplace(f.name, ExportedFunction {f.result, f.parameters, recordAdapter(*module, f)});
		}
	}
	if (!module->name.empty()) {
		module->recorder->setModuleName(module->name);
	}
	sealed->name = module->name;
	sealed->imports = module->imports;
	auto recorded = std::make_shared<const nir::Module>(module->recorder->finish());
	// the checks of the builder should leave the verifier nothing to find; a compile must not depend on that
	requireValid(*recorded);
	sealed->nir = std::move(recorded);
	module->sealed = std::move(sealed);
	return module->sealed;
}

extern "C" {

// ---- modules and functions ---------------------------------------------------------------------------------------

NautilusModuleRef nautilus_module_create(void) {
	return guarded<NautilusModuleRef>(nullptr, [] { return new NautilusOpaqueModule(); });
}

void nautilus_module_dispose(NautilusModuleRef module) {
	delete module;
}

NautilusFunctionRef nautilus_module_add_function(NautilusModuleRef module, NautilusStringRef name, NautilusType result,
                                                 const NautilusType* params, size_t param_count,
                                                 NautilusLinkage linkage) {
	return guarded<NautilusFunctionRef>(nullptr, [&] {
		require(module != nullptr, "module is NULL");
		check(!module->closed, NAUTILUS_ERROR_INVALID_STATE,
		      "the module was compiled or printed and can no longer be extended");
		const auto functionName = std::string(view(name));
		require(!functionName.empty() && functionName.find('\0') == std::string::npos,
		        "a function needs a name without NUL");
		require(isType(result), "the result type is not a type");
		require(params != nullptr || param_count == 0, "params is NULL");
		require(linkage == NAUTILUS_LINKAGE_INTERNAL || linkage == NAUTILUS_LINKAGE_EXPORTED, "invalid linkage");
		const auto types = std::span(params, param_count);
		std::vector<Type> parameterTypes;
		for (const auto type : types) {
			requireCoreType(type);
			parameterTypes.push_back(internalType(type));
		}
		require(!module->names.contains(functionName), "the module has a function with this name");

		// a value of one function must not pass for one of another, in any module
		static std::atomic<uint32_t> nextSerial {1};
		auto serial = nextSerial.fetch_add(1, std::memory_order_relaxed);
		while (serial == 0) {
			serial = nextSerial.fetch_add(1, std::memory_order_relaxed);
		}
		module->names.insert(functionName);
		auto& f = module->functions.emplace_back();
		f.module = module;
		f.name = functionName;
		f.serial = serial;
		f.result = result;
		f.parameters.assign(types.begin(), types.end());
		f.exported = linkage == NAUTILUS_LINKAGE_EXPORTED;
		f.recorder = &module->recorder->addFunction(functionName, parameterTypes, f.exported);
		openScope(f, Scope::Kind::Function);
		// the parameters are the first values
		for (uint32_t i = 0; i < f.parameters.size(); ++i) {
			define(f, f.parameters[i], f.recorder->parameter(i));
		}
		return &f;
	});
}

NautilusStatus nautilus_module_set_name(NautilusModuleRef module, NautilusStringRef name) {
	return status([&] {
		require(module != nullptr, "module is NULL");
		check(!module->closed, NAUTILUS_ERROR_INVALID_STATE,
		      "the module was compiled or printed and can no longer be named");
		module->name = nonEmpty(name, "the name of the module is empty");
	});
}

NautilusStatus nautilus_function_finish(NautilusFunctionRef function) {
	if (function != nullptr && function->finished && function->status == NAUTILUS_OK) {
		return NAUTILUS_OK;
	}
	const auto result = buildStatus(function, [](Function& f) {
		check(f.scopes.size() == 1, NAUTILUS_ERROR_INVALID_STATE, "a construct is not closed");
		if (f.recorder->reachable()) {
			check(f.result == NAUTILUS_TYPE_VOID, NAUTILUS_ERROR_INVALID_STATE,
			      "a path gets to the end of the function without returning a value");
			f.recorder->ret({0, Type::v});
		}
	});
	if (function != nullptr) {
		function->finished = true;
		// what only the building needed
		function->values = {};
		if (result != NAUTILUS_OK) {
			setError(function->status, function->message);
		}
	}
	return result;
}

NautilusStatus nautilus_module_print(NautilusModuleRef module, NautilusString* out) {
	return status([&] {
		require(module != nullptr, "module is NULL");
		require(out != nullptr, "out is NULL");
		*out = own(nautilus::nir::print(*seal(module)->nir));
	});
}

// ---- values ------------------------------------------------------------------------------------------------------

NautilusType nautilus_value_type(NautilusFunctionRef function, NautilusValue value) {
	if (function == nullptr || value.function != function->serial || value.id >= function->values.size()) {
		return NAUTILUS_TYPE_VOID;
	}
	return function->values[value.id].type;
}

NautilusValue nautilus_build_param(NautilusFunctionRef function, uint32_t index) {
	return buildValue(function, [&](Function& f) -> NautilusValue {
		require(index < f.parameters.size(), "the function has no parameter with this index");
		return {index, f.serial};
	});
}

NautilusValue nautilus_build_int(NautilusFunctionRef function, NautilusType type, int64_t value) {
	return buildValue(function, [&](Function& f) {
		require(isType(type), "not a type");
		requireType(isInteger(type), "an integer constant needs an integer type");
		return define(f, type, constant(f, type, value));
	});
}

NautilusValue nautilus_build_float(NautilusFunctionRef function, NautilusType type, double value) {
	return buildValue(function, [&](Function& f) {
		require(isType(type), "not a type");
		requireType(isFloat(type), "a float constant needs a float type");
		auto& ops = f.recorder->operations();
		return define(f, type,
		              type == NAUTILUS_TYPE_F32 ? ops.traceConstant(Type::f32, static_cast<float>(value))
		                                        : ops.traceConstant(Type::f64, value));
	});
}

NautilusValue nautilus_build_bool(NautilusFunctionRef function, bool value) {
	return buildValue(function, [&](Function& f) {
		return define(f, NAUTILUS_TYPE_BOOL, f.recorder->operations().traceConstant(Type::b, value));
	});
}

NautilusValue nautilus_build_pointer(NautilusFunctionRef function, const void* address) {
	return buildValue(function, [&](Function& f) {
		return define(f, NAUTILUS_TYPE_PTR,
		              f.recorder->operations().traceConstant(Type::ptr, const_cast<void*>(address)));
	});
}

NautilusValue nautilus_build_symbol(NautilusFunctionRef function, NautilusStringRef name) {
	return buildValue(function, [&](Function& f) {
		return define(f, NAUTILUS_TYPE_PTR,
		              f.module->recorder->symbol(*f.recorder, nonEmpty(name, "the name of the symbol is empty")));
	});
}

NautilusValue nautilus_build_bytes(NautilusFunctionRef function, NautilusType type, const void* bytes, size_t size) {
	return buildValue(function, [&](Function& f) {
		const auto* info = extensionInfo(type);
		require(info != nullptr, "not a type of a plugin");
		require(bytes != nullptr && size == info->size, "the constant does not have the size of its type");
		const auto constant = std::span(static_cast<const std::byte*>(bytes), size);
		return define(f, type,
		              f.recorder->operations().extensionConstant(static_cast<uint8_t>(typeIdOf(type)), constant));
	});
}

NautilusValue nautilus_build_data(NautilusFunctionRef function, const void* bytes, size_t size, uint32_t align) {
	return buildValue(function, [&](Function& f) {
		require(bytes != nullptr && size > 0, "a data object must not be empty");
		require(size <= UINT32_MAX, "a data object must be smaller than 4 GiB");
		require(std::has_single_bit(align) && align <= 4096, "the alignment must be a power of two of at most 4096");
		const auto data = std::span(static_cast<const std::byte*>(bytes), size);
		return define(f, NAUTILUS_TYPE_PTR, f.recorder->operations().traceData(data, align));
	});
}

NautilusValue nautilus_build_binding(NautilusFunctionRef function, NautilusStringRef name, uint32_t size,
                                     uint32_t align) {
	return buildValue(function, [&](Function& f) {
		const auto binding = nonEmpty(name, "the name of the binding is empty");
		require(std::has_single_bit(align), "the alignment must be a power of two");
		const auto [known, added] =
		    f.module->bindings.try_emplace(binding, NautilusOpaqueModule::Binding {size, align});
		require(known->second.size == size && known->second.align == align,
		        "the module uses the binding with another size or alignment");
		return define(f, NAUTILUS_TYPE_PTR, f.recorder->operations().traceBinding(binding, size, align));
	});
}

NautilusValue nautilus_build_variable(NautilusFunctionRef function, NautilusValue initial) {
	return buildValue(function, [&](Function& f) {
		const auto& value = lookup(f, initial);
		requireType(value.type != NAUTILUS_TYPE_VOID, "a variable needs a value");
		return define(f, value.type, f.recorder->operations().traceCopy(refOf(value)), true);
	});
}

NautilusStatus nautilus_build_assign(NautilusFunctionRef function, NautilusValue variable, NautilusValue value) {
	return buildStatus(function, [&](Function& f) {
		require(lookup(f, variable).variable, "the target of an assignment must be a variable");
		const auto [target, source] = lookupPair(f, variable, value);
		f.recorder->operations().traceAssignment(refOf(target), refOf(source), internalType(target.type));
	});
}

// ---- operations --------------------------------------------------------------------------------------------------

NautilusValue nautilus_build_binary(NautilusFunctionRef function, NautilusBinaryOp op, NautilusValue left,
                                    NautilusValue right) {
	return buildValue(function, [&](Function& f) {
		static constexpr Op ops[] = {Op::ADD,  Op::SUB, Op::MUL,  Op::DIV, Op::MOD,
		                             Op::BAND, Op::BOR, Op::BXOR, Op::LSH, Op::RSH};
		require(op >= NAUTILUS_OP_ADD && op <= NAUTILUS_OP_SHR, "not a binary operation");
		const auto [a, b] = lookupPair(f, left, right);
		const bool arithmetic = op <= NAUTILUS_OP_DIV;
		const bool logic = op >= NAUTILUS_OP_AND && op <= NAUTILUS_OP_XOR;
		if (!isInteger(a.type) && !(arithmetic && isFloat(a.type)) && !(logic && a.type == NAUTILUS_TYPE_BOOL)) {
			failTypes(std::string("the operation does not take operands of type ") + nameOf(a.type));
		}
		return define(f, a.type, binary(f, ops[op], a, b));
	});
}

NautilusValue nautilus_build_compare(NautilusFunctionRef function, NautilusCompareOp op, NautilusValue left,
                                     NautilusValue right) {
	return buildValue(function, [&](Function& f) {
		static constexpr Op ops[] = {Op::EQ, Op::NEQ, Op::LT, Op::LTE, Op::GT, Op::GTE};
		require(op >= NAUTILUS_CMP_EQ && op <= NAUTILUS_CMP_GE, "not a comparison");
		const auto [a, b] = lookupPair(f, left, right);
		requireType(a.type != NAUTILUS_TYPE_BOOL || op <= NAUTILUS_CMP_NE, "bools compare with EQ and NE only");
		requireType(isType(a.type), "the operations of the plugin compare values of its types");
		return define(f, NAUTILUS_TYPE_BOOL,
		              f.recorder->operations().traceBinaryOp(ops[op], Type::b, refOf(a), refOf(b)));
	});
}

NautilusValue nautilus_build_neg(NautilusFunctionRef function, NautilusValue value) {
	return buildValue(function, [&](Function& f) {
		const auto operand = lookup(f, value);
		const auto type = internalType(operand.type);
		auto& ops = f.recorder->operations();
		if (isFloat(operand.type)) {
			return define(f, operand.type, ops.traceUnaryOp(Op::NEGATE, type, refOf(operand)));
		}
		requireType(isInteger(operand.type), "only integers and floats can be negated");
		const auto zero = constant(f, operand.type, 0);
		return define(f, operand.type, ops.traceBinaryOp(Op::SUB, type, zero, refOf(operand)));
	});
}

NautilusValue nautilus_build_not(NautilusFunctionRef function, NautilusValue value) {
	return buildValue(function, [&](Function& f) {
		const auto& operand = lookup(f, value);
		const bool isBool = operand.type == NAUTILUS_TYPE_BOOL;
		requireType(isBool || isInteger(operand.type), "only bools and integers can be complemented");
		// the tracer's NEGATE of an integer is the complement
		return define(f, operand.type,
		              f.recorder->operations().traceUnaryOp(isBool ? Op::NOT : Op::NEGATE, internalType(operand.type),
		                                                    refOf(operand)));
	});
}

NautilusValue nautilus_build_cast(NautilusFunctionRef function, NautilusValue value, NautilusType type) {
	return buildValue(function, [&](Function& f) {
		requireCoreType(type);
		const auto& operand = lookup(f, value);
		const bool toPointer = type == NAUTILUS_TYPE_PTR, fromPointer = operand.type == NAUTILUS_TYPE_PTR;
		if (operand.type == NAUTILUS_TYPE_VOID || !isType(operand.type) ||
		    (toPointer && !fromPointer && !isInteger(operand.type)) ||
		    (fromPointer && !toPointer && !isInteger(type))) {
			failTypes(std::string("no conversion from ") + nameOf(operand.type) + " to " + nameOf(type));
		}
		return define(f, type, f.recorder->operations().traceUnaryOp(Op::CAST, internalType(type), refOf(operand)));
	});
}

NautilusValue nautilus_build_select(NautilusFunctionRef function, NautilusValue condition, NautilusValue a,
                                    NautilusValue b) {
	return buildValue(function, [&](Function& f) {
		const auto& test = lookupBool(f, condition);
		const auto [first, second] = lookupPair(f, a, b);
		return define(f, first.type,
		              f.recorder->operations().traceTernaryOp(Op::SELECT, internalType(first.type), refOf(test),
		                                                      refOf(first), refOf(second)));
	});
}

// ---- memory ------------------------------------------------------------------------------------------------------

NautilusValue nautilus_build_offset(NautilusFunctionRef function, NautilusValue pointer, NautilusValue bytes) {
	return buildValue(function, [&](Function& f) {
		const auto& base = lookupPointer(f, pointer);
		const auto& offset = lookup(f, bytes);
		requireType(offset.type == NAUTILUS_TYPE_I64 || offset.type == NAUTILUS_TYPE_U64,
		            "an offset must be an i64 or a u64");
		return define(f, NAUTILUS_TYPE_PTR, binary(f, Op::ADD, base, offset));
	});
}

NautilusValue nautilus_build_load(NautilusFunctionRef function, NautilusType type, NautilusValue pointer) {
	return buildValue(function, [&](Function& f) {
		requireValueType(type);
		const auto& address = lookupPointer(f, pointer);
		return define(f, type, f.recorder->operations().traceUnaryOp(Op::LOAD, internalType(type), refOf(address)));
	});
}

NautilusStatus nautilus_build_store(NautilusFunctionRef function, NautilusValue pointer, NautilusValue value) {
	return buildStatus(function, [&](Function& f) {
		const auto& address = lookupPointer(f, pointer);
		const auto& source = lookup(f, value);
		requireType(source.type != NAUTILUS_TYPE_VOID, "the operand has no value");
		f.recorder->operations().traceBinaryOp(Op::STORE, Type::v, refOf(address), refOf(source));
	});
}

NautilusValue nautilus_build_alloca(NautilusFunctionRef function, uint32_t size, uint32_t align) {
	return buildValue(function, [&](Function& f) {
		require(size > 0, "the size of a stack slot must not be 0");
		require(std::has_single_bit(align) && align <= 16, "the alignment must be a power of two of at most 16");
		return define(f, NAUTILUS_TYPE_PTR, f.recorder->operations().traceAlloca(size, align));
	});
}

// ---- calls -------------------------------------------------------------------------------------------------------

NautilusValue nautilus_build_call(NautilusFunctionRef function, NautilusFunctionRef callee, const NautilusValue* args,
                                  size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		require(callee != nullptr, "callee is NULL");
		require(callee->module == f.module, "the callee is a function of another module");
		const auto arguments = argumentsOf(f, args, arg_count, &callee->parameters);
		return define(
		    f, callee->result,
		    f.module->recorder->call(*f.recorder, *callee->recorder, internalType(callee->result), arguments));
	});
}

NautilusValue nautilus_build_function_address(NautilusFunctionRef function, NautilusFunctionRef callee) {
	return buildValue(function, [&](Function& f) {
		require(callee != nullptr, "callee is NULL");
		require(callee->module == f.module, "the callee is a function of another module");
		return define(f, NAUTILUS_TYPE_PTR, f.module->recorder->functionAddress(*f.recorder, *callee->recorder));
	});
}

NautilusValue nautilus_build_call_native(NautilusFunctionRef function, NautilusFunctionPointer target,
                                         NautilusType result, const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		require(target != nullptr, "target is NULL");
		require(isType(result), "the result type is not a type");
		const auto arguments = argumentsOf(f, args, arg_count, nullptr);
		nautilus::FunctionAttributes attributes;
		attributes.noUnwind = true;
		return define(f, result,
		              f.recorder->operations().traceCall(reinterpret_cast<void*>(target), internalType(result),
		                                                 arguments, attributes));
	});
}

NautilusValue nautilus_build_call_native_guaranteed(NautilusFunctionRef function, NautilusFunctionPointer target,
                                                    NautilusGuarantees guarantees, NautilusType result,
                                                    const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		require(target != nullptr, "target is NULL");
		require(isType(result), "the result type is not a type");
		const auto arguments = argumentsOf(f, args, arg_count, nullptr);
		return define(f, result,
		              f.recorder->operations().traceCall(reinterpret_cast<void*>(target), internalType(result),
		                                                 arguments, attributesOf(guarantees)));
	});
}

NautilusValue nautilus_build_call_symbol(NautilusFunctionRef function, NautilusStringRef name, NautilusType result,
                                         const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		const auto target = nonEmpty(name, "the name of the function is empty");
		return callNative(f, {nullptr, target}, std::nullopt, result, args, arg_count);
	});
}

NautilusValue nautilus_build_call_indirect(NautilusFunctionRef function, NautilusValue target, NautilusType result,
                                           const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		require(isType(result), "the result type is not a type");
		const auto address = refOf(lookupPointer(f, target));
		const auto arguments = argumentsOf(f, args, arg_count, nullptr);
		nautilus::FunctionAttributes attributes;
		attributes.noUnwind = true;
		return define(f, result,
		              f.recorder->operations().traceIndirectCall(address, internalType(result), arguments, attributes));
	});
}

NautilusStatus nautilus_build_check_raised(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		static const auto id = findIntrinsic(nautilus_string_ref("core.check_raised"));
		f.module->recorder->callIntrinsic(*f.recorder, id, Type::v, {});
	});
}

NautilusValue nautilus_build_call_native_throwing(NautilusFunctionRef function, NautilusFunctionPointer target,
                                                  NautilusFunctionPointer capture_thunk, NautilusType result,
                                                  const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		require(target != nullptr, "target is NULL");
		require(capture_thunk != nullptr, "capture_thunk is NULL");
		return callNative(f, {reinterpret_cast<const void*>(target), {}},
		                  NativeSymbol {reinterpret_cast<const void*>(capture_thunk), {}}, result, args, arg_count);
	});
}

NautilusValue nautilus_build_call_symbol_throwing(NautilusFunctionRef function, NautilusStringRef name,
                                                  NautilusStringRef capture_thunk, NautilusType result,
                                                  const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		const auto target = nonEmpty(name, "the name of the function is empty");
		const auto thunk = nonEmpty(capture_thunk, "the name of the capture thunk is empty");
		return callNative(f, {nullptr, target}, NativeSymbol {nullptr, thunk}, result, args, arg_count);
	});
}

NautilusValue nautilus_build_call_imported(NautilusFunctionRef function, NautilusStringRef module,
                                           NautilusStringRef name, NautilusImportKind kind, NautilusType result,
                                           const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		const auto moduleName = nonEmpty(module, "the name of the module is empty");
		const auto functionName = nonEmpty(name, "the name of the function is empty");
		require(kind == NAUTILUS_IMPORT_MAY_THROW || kind == NAUTILUS_IMPORT_NO_THROW, "invalid kind of import");
		require(isType(result), "the result type is not a type");
		const auto arguments = argumentsOf(f, args, arg_count, nullptr);
		const auto type = internalType(result);
		const bool noThrow = kind == NAUTILUS_IMPORT_NO_THROW;
		declareImport(*f.module, moduleName, functionName, type, arguments, noThrow, false);
		return define(
		    f, result,
		    noThrow ? f.module->recorder->callImported(*f.recorder, moduleName, functionName, type, arguments, true)
		            : callThroughAdapter(f, moduleName, functionName, type, arguments));
	});
}

NautilusValue nautilus_build_call_intrinsic(NautilusFunctionRef function, NautilusStringRef name,
                                            const NautilusValue* args, size_t arg_count) {
	return buildValue(function, [&](Function& f) {
		if (const auto* composed = findComposed(name, true)) {
			const auto inputs = argumentsOf(f, args, arg_count, nullptr, true);
			const auto type = typeOf(nautilus::nir::makeTypeWord(composed->result));
			checkTypes(composed->operandTypes, inputs, composed->result, type);
			return define(f, type, composed->record(f.recorder->operations(), inputs));
		}
		const auto id = findIntrinsic(name);
		const auto& signature = nautilus::ext::ExtensionRegistry::instance().intrinsic(id)->signature;
		const auto arguments = argumentsOf(f, args, arg_count, nullptr, true);
		require(arguments.size() + 1 == signature.size(), "the call has the wrong number of arguments");
		for (size_t i = 0; i < arguments.size(); ++i) {
			if (nautilus::engine::details::signatureWord(arguments[i].type) != signature[i + 1]) {
				failTypes("argument " + std::to_string(i) + " must be a " + nameOf(typeOf(signature[i + 1])));
			}
		}
		const auto result = typeOf(signature[0]);
		return define(f, result, f.module->recorder->callIntrinsic(*f.recorder, id, internalType(result), arguments));
	});
}

bool nautilus_has_intrinsic(NautilusStringRef name) {
	return guarded(false, [&] {
		if (findComposed(name, true) == nullptr) {
			(void) findIntrinsic(name);
		}
		return true;
	});
}

NautilusValue nautilus_build_extension(NautilusFunctionRef function, NautilusStringRef name, NautilusType result,
                                       const NautilusValue* operands, size_t operand_count) {
	return buildValue(function, [&](Function& f) {
		require(isType(result) || extensionInfo(result) != nullptr, "the result type is not a type");
		const auto* composed = findComposed(name, false);
		const auto opcode = composed == nullptr ? findOperation(name) : uint16_t {0};
		const auto inputs = argumentsOf(f, operands, operand_count, nullptr, true);
		if (composed != nullptr) {
			checkTypes(composed->operandTypes, inputs, composed->result, result);
			return define(f, result, reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT, [&] {
				              return composed->record(f.recorder->operations(), inputs);
			              }));
		}
		const auto& signature = nautilus::ext::ExtensionRegistry::instance().op(opcode)->sig;
		if (!signature.operandTypes.empty()) {
			checkTypes(signature.operandTypes, inputs,
			           signature.resultFromOperand == 255 ? signature.result
			                                              : signature.operandTypes[signature.resultFromOperand],
			           result);
		}
		return define(f, result, reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT, [&]() -> TypedValueRef {
			              return f.recorder->operations().traceExtOp(opcode, static_cast<uint8_t>(typeIdOf(result)),
			                                                         inputs, {}, 0);
		              }));
	});
}

bool nautilus_has_extension(NautilusStringRef name) {
	return guarded(false, [&] {
		if (findComposed(name, false) == nullptr) {
			(void) findOperation(name);
		}
		return true;
	});
}

// ---- control flow ------------------------------------------------------------------------------------------------

NautilusStatus nautilus_begin_if(NautilusFunctionRef function, NautilusValue condition) {
	return buildStatus(function, [&](Function& f) {
		f.recorder->beginIf(refOf(lookupBool(f, condition)));
		openScope(f, Scope::Kind::Then);
	});
}

NautilusStatus nautilus_begin_if_probability(NautilusFunctionRef function, NautilusValue condition,
                                             double probability) {
	return buildStatus(function, [&](Function& f) {
		const auto taken = requireProbability(probability);
		f.recorder->beginIf(refOf(lookupBool(f, condition)), taken);
		openScope(f, Scope::Kind::Then);
	});
}

NautilusStatus nautilus_begin_else(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		requireScope(f, Scope::Kind::Then, "the innermost open construct is not an if without an else");
		f.scopes.pop_back();
		f.recorder->beginElse();
		openScope(f, Scope::Kind::Else);
	});
}

NautilusStatus nautilus_end_if(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		const auto kind = f.scopes.back().kind;
		check(kind == Scope::Kind::Then || kind == Scope::Kind::Else, NAUTILUS_ERROR_INVALID_STATE,
		      "the innermost open construct is not an if");
		f.scopes.pop_back();
		f.recorder->endIf();
	});
}

NautilusStatus nautilus_begin_loop(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		f.recorder->beginLoop();
		openScope(f, Scope::Kind::LoopCondition);
	});
}

NautilusStatus nautilus_loop_while(NautilusFunctionRef function, NautilusValue condition) {
	return buildStatus(function, [&](Function& f) {
		requireScope(f, Scope::Kind::LoopCondition, "the innermost open construct is not a loop in its condition part");
		f.recorder->loopWhile(refOf(lookupBool(f, condition)));
		// the scope of the condition stays open: its values can be used in the body and the step
		openScope(f, Scope::Kind::LoopBody);
	});
}

NautilusStatus nautilus_loop_while_probability(NautilusFunctionRef function, NautilusValue condition,
                                               double probability) {
	return buildStatus(function, [&](Function& f) {
		requireScope(f, Scope::Kind::LoopCondition, "the innermost open construct is not a loop in its condition part");
		const auto taken = requireProbability(probability);
		f.recorder->loopWhile(refOf(lookupBool(f, condition)), taken);
		openScope(f, Scope::Kind::LoopBody);
	});
}

NautilusStatus nautilus_loop_step(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		requireScope(f, Scope::Kind::LoopBody, "the innermost open construct is not a loop in its body");
		f.scopes.pop_back();
		f.recorder->loopStep();
		openScope(f, Scope::Kind::LoopStep);
	});
}

NautilusStatus nautilus_end_loop(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		const auto kind = f.scopes.back().kind;
		check(kind == Scope::Kind::LoopBody || kind == Scope::Kind::LoopStep, NAUTILUS_ERROR_INVALID_STATE,
		      "the innermost open construct is not a loop in its body or step");
		f.scopes.pop_back();
		f.scopes.pop_back();
		f.recorder->endLoop();
	});
}

NautilusStatus nautilus_set_loop_attributes(NautilusFunctionRef function, NautilusLoopAttributes attributes) {
	return buildStatus(function, [&](Function& f) {
		require(nautilus::nir::validLoopAttributes(attributes),
		        "unknown loop attributes, or NAUTILUS_LOOP_VECTORIZE with NAUTILUS_LOOP_NO_VECTORIZE");
		check(f.recorder->setLoopAttributes(attributes), NAUTILUS_ERROR_INVALID_STATE, "no loop is open");
	});
}

NautilusValue nautilus_begin_for(NautilusFunctionRef function, NautilusValue begin, NautilusValue end,
                                 NautilusValue step) {
	return buildValue(function, [&](Function& f) {
		const auto [first, last] = lookupPair(f, begin, end);
		requireType(isInteger(first.type), "the bounds of a for must be integers");
		requireType(lookup(f, step).type == first.type, "the step of a for must have the type of its bounds");
		auto& ops = f.recorder->operations();
		const auto type = first.type;
		const auto lastRef = refOf(last);
		const TypedValueRef index = ops.traceCopy(refOf(first));
		f.recorder->beginLoop();
		f.recorder->loopWhile(ops.traceBinaryOp(Op::LT, Type::b, index, lastRef));
		openScope(f, Scope::Kind::ForHeader);
		const auto value = define(f, type, index, true);
		f.forLoops.push_back({value, step});
		openScope(f, Scope::Kind::ForBody);
		return value;
	});
}

NautilusStatus nautilus_end_for(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		requireScope(f, Scope::Kind::ForBody, "the innermost open construct is not a for");
		f.scopes.pop_back();
		const auto loop = f.forLoops.back();
		f.forLoops.pop_back();
		f.recorder->loopStep();
		const auto [index, step] = lookupPair(f, loop.index, loop.step);
		const TypedValueRef next = binary(f, Op::ADD, index, step);
		f.recorder->operations().traceAssignment(refOf(index), next, internalType(index.type));
		f.recorder->endLoop();
		f.scopes.pop_back();
	});
}

NautilusStatus nautilus_build_break(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		requireLoopBody(f);
		f.recorder->breakLoop();
	});
}

NautilusStatus nautilus_build_continue(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		requireLoopBody(f);
		f.recorder->continueLoop();
	});
}

NautilusStatus nautilus_build_return(NautilusFunctionRef function, NautilusValue value) {
	return buildStatus(function, [&](Function& f) {
		const auto& result = lookup(f, value);
		if (f.result == NAUTILUS_TYPE_VOID || result.type != f.result) {
			failTypes(std::string("the function returns ") + nameOf(f.result) + ", not " + nameOf(result.type));
		}
		f.recorder->ret(refOf(result));
	});
}

NautilusStatus nautilus_build_return_void(NautilusFunctionRef function) {
	return buildStatus(function, [](Function& f) {
		requireType(f.result == NAUTILUS_TYPE_VOID, "the function returns a value");
		f.recorder->ret({0, Type::v});
	});
}

} // extern "C"
