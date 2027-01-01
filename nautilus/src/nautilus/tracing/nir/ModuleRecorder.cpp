#include "nautilus/tracing/nir/ModuleRecorder.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/tracing/nir/NirTracerParts.hpp"
#include "nautilus/tracing/nir/SessionState.hpp"
#include <cassert>
#include <utility>

namespace nautilus::tracing::nirtrace {

FunctionRecorder::FunctionRecorder(NirTracer& session, nir::Module& module, common::Arena& arena,
                                   const engine::Options& options, std::span<const Type> parameters)
    : trace_(module), tagRecorder_(arena) {
	trace_.reset(module);
	tracer_.session_ = &session;
	tracer_.state.emplace(NirTracer::TraceScope {tagRecorder_, trace_, explorer_, options});
	parameters_.reserve(parameters.size());
	for (uint32_t i = 0; i < parameters.size(); ++i) {
		parameters_.push_back(tracer_.registerFunctionArgument(parameters[i], i));
	}
}

void FunctionRecorder::leaveTo(uint32_t target) {
	if (reachable()) {
		tracer_.jumpTo(target);
	}
}

void FunctionRecorder::enter(uint32_t block) {
	trace().setCurrentBlock(block);
	tracer_.paused_ = trace().blocks[block].preds.empty();
}

void FunctionRecorder::close() {
	const auto construct = open_.back();
	open_.pop_back();
	if (construct.live) {
		enter(construct.exitBlock);
	}
}

// ---- if ----------------------------------------------------------------------------------------------------------

void FunctionRecorder::beginIf(const TypedValueRef& condition, double probability) {
	Construct construct {Construct::Part::Then, reachable()};
	if (construct.live) {
		construct.exitBlock = trace().createBlock();
		const auto thenBlock = trace().createBlock();
		construct.secondBlock = trace().createBlock();
		tracer_.emitBranch(condition, probability, thenBlock, construct.secondBlock);
		enter(thenBlock);
	}
	open_.push_back(construct);
}

void FunctionRecorder::beginElse() {
	auto& construct = open_.back();
	assert(construct.part == Construct::Part::Then);
	construct.part = Construct::Part::Else;
	if (construct.live) {
		leaveTo(construct.exitBlock);
		enter(construct.secondBlock);
	}
}

void FunctionRecorder::endIf() {
	if (open_.back().part == Construct::Part::Then) {
		beginElse(); // an empty else arm
	}
	assert(open_.back().part == Construct::Part::Else);
	if (open_.back().live) {
		leaveTo(open_.back().exitBlock);
	}
	close();
}

// ---- loops -------------------------------------------------------------------------------------------------------

void FunctionRecorder::beginLoop() {
	Construct construct {Construct::Part::LoopHeader, reachable()};
	if (construct.live) {
		construct.headerBlock = trace().createBlock();
		construct.exitBlock = trace().createBlock();
		construct.secondBlock = trace().createBlock();
		leaveTo(construct.headerBlock);
		enter(construct.headerBlock);
	}
	open_.push_back(construct);
}

void FunctionRecorder::loopWhile(const TypedValueRef& condition, double probability) {
	auto& construct = open_.back();
	assert(construct.part == Construct::Part::LoopHeader);
	construct.part = Construct::Part::LoopBody;
	if (reachable()) {
		const auto bodyBlock = trace().createBlock();
		tracer_.emitBranch(condition, probability, bodyBlock, construct.exitBlock);
		enter(bodyBlock);
	}
}

void FunctionRecorder::loopStep() {
	auto& construct = open_.back();
	assert(construct.part == Construct::Part::LoopBody);
	construct.part = Construct::Part::LoopStep;
	// a body that no `continue` leaves runs on into the step: no block of its own is needed
	if (construct.live && !trace().blocks[construct.secondBlock].preds.empty()) {
		leaveTo(construct.secondBlock);
		enter(construct.secondBlock);
	}
}

void FunctionRecorder::endLoop() {
	if (open_.back().part == Construct::Part::LoopBody) {
		loopStep();
	}
	assert(open_.back().part == Construct::Part::LoopStep);
	if (open_.back().live) {
		leaveTo(open_.back().headerBlock);
	}
	close();
}

bool FunctionRecorder::setLoopAttributes(uint32_t attributes) {
	for (auto it = open_.rbegin(); it != open_.rend(); ++it) {
		if (it->part != Construct::Part::Then && it->part != Construct::Part::Else) {
			if (it->live) {
				trace().blocks[it->headerBlock].loop = attributes;
			}
			return true;
		}
	}
	return false;
}

FunctionRecorder::Construct& FunctionRecorder::innermostLoop() {
	for (auto it = open_.rbegin(); it != open_.rend(); ++it) {
		if (it->part != Construct::Part::Then && it->part != Construct::Part::Else) {
			assert(it->part == Construct::Part::LoopBody);
			return *it;
		}
	}
	throw RuntimeException("ModuleRecorder: an exit of a loop outside of one");
}

void FunctionRecorder::breakLoop() {
	leaveTo(innermostLoop().exitBlock);
	tracer_.paused_ = true;
}

void FunctionRecorder::continueLoop() {
	leaveTo(innermostLoop().secondBlock);
	tracer_.paused_ = true;
}

void FunctionRecorder::ret(const TypedValueRef& value) {
	tracer_.traceReturnOperation(value.type, value);
	tracer_.paused_ = true;
}

// ---- the module --------------------------------------------------------------------------------------------------

ModuleRecorder::ModuleRecorder() {
	session_.sessionState_ = std::make_unique<NirTracer::SessionState>();
	session_.arena_ = &arena_;
	// without snapshots no operation is ever taken for another one
	session_.controlFlow_ = NirTracer::ControlFlow::Explicit;
	session_.untaggedEnd_ = nir::NONE; // the operations come from calls: their stacks say nothing about loops
}

ModuleRecorder::~ModuleRecorder() = default;

FunctionRecorder& ModuleRecorder::addFunction(const std::string& name, std::span<const Type> parameters,
                                              bool exported) {
	auto& session = *session_.sessionState_;
	auto& entry = functions_.emplace_back(name, exported, session_, session.module, arena_, options_, parameters);
	const auto index = session.indexOf(name);
	if (index != functions_.size() - 1) {
		functions_.pop_back();
		throw RuntimeException("ModuleRecorder: the function '" + name + "' is declared twice");
	}
	indexOf_.emplace(&entry.recorder, index);
	return entry.recorder;
}

TypedValueRef ModuleRecorder::call(FunctionRecorder& caller, const FunctionRecorder& callee, Type resultType,
                                   const std::vector<TypedValueRef>& arguments) {
	auto& tracer = caller.tracer_;
	if (!caller.reachable()) {
		return {0, resultType};
	}
	const auto index = indexOf_.at(&callee);
	const auto first = caller.trace().nextId();
	// the callee may throw until `inferNoUnwind` has seen it
	const TypedValueRef result = tracer.recordCallRecord(first, {}, tracer.internalCallee(index), true, resultType,
	                                                     arguments, {}, false, nullptr);
	caller.calls_.push_back({index, caller.trace().recs[first].c + 1 + static_cast<uint32_t>(arguments.size())});
	return result;
}

TypedValueRef ModuleRecorder::functionAddress(FunctionRecorder& function, const FunctionRecorder& callee) {
	if (!function.reachable()) {
		return {0, Type::ptr};
	}
	auto& tracer = function.tracer_;
	const auto first = function.trace().nextId();
	const auto target = tracer.internalCallee(indexOf_.at(&callee));
	return tracer.finish(first, {}, tracer.emit(nir::Op::FuncAddr, nir::TypeId::Ptr, 0, target), Type::ptr);
}

TypedValueRef ModuleRecorder::recordCall(FunctionRecorder& caller, uint32_t callee, bool mayThrow,
                                         uint32_t captureThunk, Type resultType,
                                         const std::vector<TypedValueRef>& arguments) {
	const auto first = caller.trace().nextId();
	const TypedValueRef result =
	    caller.tracer_.recordCallRecord(first, {}, callee, mayThrow, resultType, arguments, {}, false, nullptr);
	if (mayThrow) {
		caller.mayThrow_ = true;
		// [argument count, arguments, cleanup list, capture thunk]
		session_.sessionState_->module.extra[caller.trace().recs[first].c + 2 + arguments.size()] = captureThunk;
	}
	return result;
}

TypedValueRef ModuleRecorder::callNative(FunctionRecorder& caller, const NativeSymbol& target,
                                         const std::optional<NativeSymbol>& captureThunk, Type resultType,
                                         const std::vector<TypedValueRef>& arguments) {
	if (!caller.reachable()) {
		return {0, resultType};
	}
	auto& tracer = caller.tracer_;
	const auto entryOf = [&](nir::PointerKind kind, const NativeSymbol& symbol) {
		return symbol.address != nullptr ? tracer.pointerEntry(kind, symbol.address, 0)
		                                 : tracer.pointerEntry(kind, symbol.name);
	};
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
	record.signature = tracer.signatureOf(resultType, arguments);
	record.attrs = captureThunk ? 0u : static_cast<uint32_t>(nir::AttrNoUnwind);
	record.target = entryOf(nir::PointerKind::Callee, target);
	const auto callee = session_.sessionState_->module.internCallee(record);
	const auto thunk = captureThunk ? entryOf(nir::PointerKind::CaptureThunk, *captureThunk) : nir::NONE;
	return recordCall(caller, callee, captureThunk.has_value(), thunk, resultType, arguments);
}

TypedValueRef ModuleRecorder::callImported(FunctionRecorder& caller, std::string_view moduleName,
                                           std::string_view functionName, Type resultType,
                                           const std::vector<TypedValueRef>& arguments, bool noThrow) {
	if (!caller.reachable()) {
		return {0, resultType};
	}
	FunctionAttributes attributes;
	attributes.noUnwind = noThrow;
	const auto callee = caller.tracer_.importedCallee(moduleName, functionName, resultType, arguments, attributes);
	return recordCall(caller, callee, !noThrow, nir::NONE, resultType, arguments);
}

void ModuleRecorder::requireImport(FunctionRecorder& caller, std::string_view moduleName, std::string_view functionName,
                                   Type resultType, const std::vector<TypedValueRef>& arguments) {
	if (caller.reachable()) {
		(void) caller.tracer_.importedCallee(moduleName, functionName, resultType, arguments, {});
	}
}

TypedValueRef ModuleRecorder::callIntrinsic(FunctionRecorder& caller, uint32_t id, Type resultType,
                                            const std::vector<TypedValueRef>& arguments) {
	if (!caller.reachable()) {
		return {0, resultType};
	}
	const auto* info = ext::ExtensionRegistry::instance().intrinsic(id);
	auto& module = session_.sessionState_->module;
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::Intrinsic);
	record.target = nir::internIntrinsic(module, id);
	record.signature =
	    module.internSignature(info->signature[0], std::span<const nir::TypeWord>(info->signature).subspan(1));
	record.attrs = info->attrs;
	const bool mayThrow = (info->attrs & nir::AttrNoUnwind) == 0;
	return recordCall(caller, module.internCallee(record), mayThrow, nir::NONE, resultType, arguments);
}

TypedValueRef ModuleRecorder::symbol(FunctionRecorder& function, std::string_view name) {
	if (!function.reachable()) {
		return {0, Type::ptr};
	}
	auto& tracer = function.tracer_;
	const auto first = function.trace().nextId();
	const auto entry = tracer.pointerEntry(nir::PointerKind::TracedAddress, name);
	return tracer.finish(first, {}, tracer.emit(nir::Op::PtrConst, nir::TypeId::Ptr, 0, entry), Type::ptr);
}

void ModuleRecorder::setModuleName(std::string_view name) {
	auto& module = session_.sessionState_->module;
	module.module.nameId = module.internName(name);
}

void ModuleRecorder::inferNoUnwind() {
	auto& session = *session_.sessionState_;
	// What throws in a recorded function by itself is a checked division or a call out of the module. Unlike the
	// inference of the conversion, which sees the calls of a cycle as throwing, this one starts from there: a recursive
	// function without one of them does not throw, and neither does a call of it.
	std::vector<uint8_t> throws(functions_.size(), 0);
	std::vector<std::vector<uint32_t>> callers(functions_.size());
	std::vector<uint32_t> work;
	for (uint32_t index = 0; index < functions_.size(); ++index) {
		auto& recorder = functions_[index].recorder;
		if (recorder.mayThrow_) {
			throws[index] = 1;
			work.push_back(index);
		}
		for (const auto& inst : recorder.trace_.recs) {
			if (throws[index]) {
				break;
			}
			if ((inst.op == static_cast<uint16_t>(nir::Op::Div) || inst.op == static_cast<uint16_t>(nir::Op::Rem)) &&
			    nir::isChecked(inst.flags)) {
				throws[index] = 1;
				work.push_back(index);
				break;
			}
		}
		for (const auto& call : recorder.calls_) {
			callers[call.callee].push_back(index);
		}
	}
	while (!work.empty()) {
		const auto index = work.back();
		work.pop_back();
		for (const auto caller : callers[index]) {
			if (!throws[caller]) {
				throws[caller] = 1;
				work.push_back(caller);
			}
		}
	}
	for (uint32_t index = 0; index < functions_.size(); ++index) {
		if (!throws[index]) {
			session.functionStates[index].attrs = nir::AttrNoUnwind;
		}
		for (const auto& call : functions_[index].recorder.calls_) {
			if (!throws[call.callee]) {
				session.module.extra[call.unwindWord] = nir::NO_UNWIND;
			}
		}
	}
}

nir::Module ModuleRecorder::finish() {
	auto& session = *session_.sessionState_;
	inferNoUnwind();
	for (uint32_t index = 0; index < functions_.size(); ++index) {
		auto& entry = functions_[index];
		if (!entry.recorder.open_.empty() || entry.recorder.reachable()) {
			throw RuntimeException("ModuleRecorder: the function '" + entry.name + "' is not complete");
		}
		session.emitFunction(index, entry.name, entry.recorder.trace_, entry.exported);
	}
	session.finish();
	return std::move(session.module);
}

} // namespace nautilus::tracing::nirtrace
