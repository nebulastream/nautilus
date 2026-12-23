#include "nautilus/tracing/nir/ModuleRecorder.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/tracing/nir/SessionState.hpp"
#include <cassert>
#include <utility>

namespace nautilus::tracing::nirtrace {

FunctionRecorder::FunctionRecorder(NirTracer& session, nir::Module& module, common::Arena& arena,
                                   const engine::Options& options, std::span<const Type> parameters)
    : trace_(module), tagRecorder_(TagAddress {}, arena) {
	trace_.reset(module);
	tracer_.session_ = &session;
	// Without snapshots no operation is ever taken for another one, so the scope runs in one pass by construction.
	tracer_.optimistic_ = true;
	tracer_.state.emplace(NirTracer::TraceScope {tagRecorder_, trace_, symbolicExecutionContext_, options});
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
		tracer_.emitBranch(condition, probability, thenBlock, construct.secondBlock, nullptr);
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
		tracer_.emitBranch(condition, probability, bodyBlock, construct.exitBlock, nullptr);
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

void ModuleRecorder::inferNoUnwind() {
	auto& session = *session_.sessionState_;
	// The only operations of a recorded function that throw are its checked divisions. Unlike the inference of the
	// conversion, which sees the calls of a cycle as throwing, this one starts from there: a recursive function without
	// a division does not throw, and neither does a call of it.
	std::vector<uint8_t> throws(functions_.size(), 0);
	std::vector<std::vector<uint32_t>> callers(functions_.size());
	std::vector<uint32_t> work;
	for (uint32_t index = 0; index < functions_.size(); ++index) {
		auto& recorder = functions_[index].recorder;
		for (const auto& inst : recorder.trace_.recs) {
			if ((inst.op == static_cast<uint16_t>(nir::Op::Div) || inst.op == static_cast<uint16_t>(nir::Op::Rem)) &&
			    (inst.flags & 2) != 0) {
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
			session.internalAttrs[index] = nir::AttrNoUnwind;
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
