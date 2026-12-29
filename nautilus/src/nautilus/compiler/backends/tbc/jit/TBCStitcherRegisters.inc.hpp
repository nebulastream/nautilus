// A part of TBCStitcher.cpp, which includes it in the middle of `Stitcher`: register assignment.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- register assignment ----------------------------------------------------------------------------------------

/// Finds the loops, and what the register assignment has to know about each word: its position in the order that
/// live ranges are measured in, and how often it runs, estimated as 8 to the power of its loop depth.
///
/// A loop is a backward branch and everything between it and its target. The code behind `coldStart` is not in this
/// order. It consists of regions that only branches lead to, and it runs in place of such a branch: a region has
/// the positions of the branches that enter it, and closes a loop there if it jumps back. If it calls something it
/// is a slow path, which hardly ever runs.
void findLoops() {
	const auto& code = fn_->code;
	const auto count = static_cast<uint32_t>(code.size());
	const uint32_t cold = std::min(fn_->coldStart, count);
	loopEnd_.assign(count, 0);
	isTarget_.assign(count, 0);
	headers_.clear();
	weight_.assign(count, 1.0f);
	positions_.resize(count);
	for (uint32_t word = 0; word < count; ++word) {
		positions_[word] = {word + 1, word + 1};
	}
	backward_.clear();
	coldEntries_.clear();
	ordered_ = true;
	uint32_t lastWord = 0;
	for (uint32_t word = 0; word < count; word += opWords(code[word].op)) {
		lastWord = word;
		forEachTarget(word, [&](uint32_t target) {
			isTarget_[target] = 1;
			if (target >= cold) {
				coldEntries_.emplace_back(target, word);
			} else if (target <= word && word < cold) {
				addLoop(target, word + 1);
			}
		});
	}
	// the code must not end in the middle of something, and neither must a region
	ordered_ = ordered_ && endsControlFlow(lastWord);
	placeColdRegions(cold);
	if (!headers_.empty()) {
		depthChanges_.clear();
		for (const uint32_t header : headers_) {
			depthChanges_.emplace_back(header, 1);
			depthChanges_.emplace_back(std::min(loopEnd_[header], count), -1);
		}
		std::sort(depthChanges_.begin(), depthChanges_.end());
		int32_t depth = 0;
		uint32_t from = 0;
		for (const auto& [word, change] : depthChanges_) {
			if (depth != 0) {
				std::fill(weight_.begin() + from, weight_.begin() + word,
				          static_cast<float>(uint32_t {1} << (3 * std::min(depth, 6))));
			}
			depth += change;
			from = word;
		}
	}
	for (const auto& [begin, end, calls] : regions_) {
		const float weight = calls ? 0.0f : weight_[positions_[begin].max - 1];
		std::fill(weight_.begin() + begin, weight_.begin() + end, weight);
	}
}

template <class F>
void forEachTarget(uint32_t word, F&& visit) const {
	if (branchTarget(fn_->code, word) >= 0) {
		visit(targetOf(word));
		const Instr& inst = fn_->code[word];
		if (inst.op >= opIndex(Op::CJMP_EQ_i32) && inst.op <= opIndex(Op::CJMP_NGE_f64)) {
			if (const auto offset = elseOffset(fn_->code[word + 1]); offset != 2) {
				visit(static_cast<uint32_t>(static_cast<int64_t>(word) + offset));
			}
		}
	}
}
bool endsControlFlow(uint32_t word) const {
	const auto op = static_cast<Op>(fn_->code[word].op);
	return op == Op::JMP || op == Op::RET;
}

/// A loop from the word `header` to the position `end`.
void addLoop(uint32_t header, uint32_t end) {
	backward_.emplace_back(header + 1, end);
	if (loopEnd_[header] == 0) {
		headers_.push_back(header);
	}
	loopEnd_[header] = std::max(loopEnd_[header], end);
}

void placeColdRegions(uint32_t cold) {
	const auto& code = fn_->code;
	const auto count = static_cast<uint32_t>(code.size());
	regions_.clear();
	std::sort(coldEntries_.begin(), coldEntries_.end());
	for (size_t i = 0; i < coldEntries_.size();) {
		const uint32_t begin = coldEntries_[i].first;
		Position at {~0u, 0};
		for (; i < coldEntries_.size() && coldEntries_[i].first == begin; ++i) {
			const uint32_t from = coldEntries_[i].second;
			ordered_ = ordered_ && from < begin; // else its position is not known yet
			at.min = std::min(at.min, positions_[from].min);
			at.max = std::max(at.max, positions_[from].max);
		}
		const uint32_t end = i < coldEntries_.size() ? coldEntries_[i].first : count;
		std::fill(positions_.begin() + begin, positions_.begin() + end, at);
		bool calls = false;
		uint32_t last = begin;
		for (uint32_t word = begin; word < end; word += opWords(code[word].op)) {
			last = word;
			const auto op = static_cast<Op>(code[word].op);
			calls = calls || op == Op::CALL || op == Op::CALL_EXT || op == Op::CALL_IND;
			forEachTarget(word, [&](uint32_t target) {
				if (target < cold && target < at.max) {
					addLoop(target, at.max);
				}
			});
		}
		ordered_ = ordered_ && endsControlFlow(last);
		regions_.push_back({begin, end, calls});
	}
}

/// The constant in a slot, if an instruction of this kind can hold it.
std::optional<int32_t> immediateOf(ImmediateKind kind, bool wide, uint16_t reg) const {
	const auto& slot = slots_.at(reg);
	if (!slot.constant) {
		return std::nullopt;
	}
	const auto value = wide ? static_cast<int64_t>(slot.bits) : int64_t {static_cast<int32_t>(slot.bits)};
	const bool fits = kind == ImmediateKind::Compare    ? Emitter::fitsCompare(value)
	                  : kind == ImmediateKind::Multiply ? Emitter::fitsMultiply(value)
	                  : kind == ImmediateKind::Scaled   ? Emitter::fitsScaled(value)
	                  : kind <= ImmediateKind::Subtract ? Emitter::fitsArithmetic(value)
	                                                    : Emitter::fitsLogical(value);
	// (the least value cannot be negated)
	if (!fits || value <= std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max()) {
		return std::nullopt;
	}
	return static_cast<int32_t>(value);
}
/// The constant that an instruction of the form Arithmetic, Scaled or Compare computes with.
std::optional<int32_t> immediateOperand(const Instr& inst, OpcodeForm form) const {
	return form.form == Form::Arithmetic ? immediateOf(form.kind, form.wide, inst.c)
	       : form.form == Form::Scaled   ? immediateOf(ImmediateKind::Scaled, true, inst.b)
	                                     : immediateOf(ImmediateKind::Compare, form.wide, inst.b);
}
/// The constant that an instruction of the form Predicate compares with, extended from its type.
std::optional<int32_t> predicateImmediate(const Instr& inst, OpcodeForm form) const {
	if (form.bits == 0) {
		return immediateOf(ImmediateKind::Compare, form.wide, inst.c);
	}
	const auto& slot = slots_.at(inst.c);
	if (!slot.constant || form.bits != 8) { // (a constant of 16 bits makes the instruction slow to decode)
		return std::nullopt;
	}
	return static_cast<int8_t>(slot.bits);
}
/// The integer constant that an instruction of the form Store writes.
std::optional<int32_t> storedImmediate(const Instr& inst, OpcodeForm form) const {
	const auto& slot = slots_.at(inst.b);
	if (!slot.constant || form.isFloat || form.size == 1) {
		return std::nullopt;
	}
	const auto value = static_cast<int64_t>(slot.bits);
	if (form.size == 3 && value != static_cast<int32_t>(value)) {
		return std::nullopt;
	}
	return static_cast<int32_t>(value);
}

/// What the analysis fills in: the table of the function, or the one of a loop that may get pins of its own.
template <bool kInLoop>
std::vector<SlotInfo>& analyzed() {
	return kInLoop ? loopSlots_ : slots_;
}
template <bool kInLoop>
void use(uint16_t reg, RegClass cls, float weight) {
	auto& slot = analyzed<kInLoop>().at(reg);
	slot.firstRead = std::min(slot.firstRead, position_.min);
	access<kInLoop>(reg, cls, weight);
}
template <bool kInLoop>
void access(uint16_t reg, RegClass cls, float weight) {
	auto& slot = analyzed<kInLoop>().at(reg);
	if (kInLoop && slot.first == ~0u) {
		touched_.push_back(reg);
	}
	slot.first = std::min(slot.first, position_.min);
	slot.last = std::max(slot.last, position_.max);
	slot.uses += weight;
	slot.classes |= static_cast<uint8_t>(cls);
}
template <bool kInLoop>
void define(uint16_t reg, RegClass cls, float weight) {
	if (reg != kNoReg) {
		access<kInLoop>(reg, cls, weight);
		analyzed<kInLoop>()[reg].written = true;
		if (slots_[reg].constant) {
			overwritten_.push_back(reg);
		}
	}
}
template <bool kInLoop>
void useOperand(uint16_t reg, OperandUse operand, float weight) {
	if (operand.role == OperandRole::Read || operand.role == OperandRole::ReadWrite) {
		use<kInLoop>(reg, operand.cls, weight);
	}
	if (operand.role == OperandRole::Write || operand.role == OperandRole::ReadWrite) {
		define<kInLoop>(reg, operand.cls, weight);
	}
}

void analyze() {
	findLoops();
	size_t overwritten;
	overwritten_.clear();
	do {
		// a slot with an initial value that is not a constant after all changes what was assumed about its
		// users
		overwritten = overwritten_.size();
		analyzeSlots();
	} while (overwritten != overwritten_.size());
}
/// Collects how the function uses the slots of its frame, and when.
void analyzeSlots() {
	slots_.assign(fn_->regSlots, SlotInfo {});
	const auto positions = fn_->code.size() + 2;
	internalCalls_.assign(positions, 0);
	externalCalls_.assign(positions, 0);
	hasInternalCalls_ = hasExternalCalls_ = hasHotExternalCalls_ = false;
	outgoingSlots_ = 0;
	for (const auto& [reg, bits] : fn_->constants) {
		auto& slot = slots_.at(reg);
		slot.constant = std::find(overwritten_.begin(), overwritten_.end(), reg) == overwritten_.end();
		slot.bits = bits;
		slot.first = 0;
	}
	for (const auto reg : fn_->argRegs) {
		slots_.at(reg).first = 0;
	}
	for (const auto& [reg, offset] : fn_->allocaRegs) {
		slots_.at(reg).first = 0;
	}
	analyzeCode<false>(0, static_cast<uint32_t>(fn_->code.size()));
}
template <bool kInLoop>
void analyzeCode(uint32_t begin, uint32_t end) {
	const auto& code = fn_->code;
	for (uint32_t word = begin; word < end; word += opWords(code[word].op)) {
		const Instr& inst = code[word];
		const float weight = weight_[word];
		position_ = positions_[word];
		const OpcodeForm form = formOf(inst.op);
		switch (form.form) {
		case Form::Nop:
		case Form::Jump:
		case Form::CheckPending:
			break;
		case Form::Move:
			use<kInLoop>(inst.b, RegClass::None, weight);
			define<kInLoop>(inst.a, RegClass::None, weight);
			break;
		case Form::Return:
			if (inst.a != kNoReg) {
				use<kInLoop>(inst.a, RegClass::None, weight);
			}
			break;
		case Form::Call: {
			const auto& site = program_.callsites.at(inst.c);
			const auto& callee = program_.functions.at(inst.b);
			hasInternalCalls_ = true;
			internalCalls_[position_.max] += kInLoop ? 0 : weight;
			for (size_t i = 0; i < site.argRegs.size(); ++i) {
				use<kInLoop>(site.argRegs[i], RegClass::None, weight);
				outgoingSlots_ = std::max<uint32_t>(outgoingSlots_, kHeaderSlots + callee.argRegs.at(i) + 1);
			}
			define<kInLoop>(inst.a, RegClass::None, weight);
			break;
		}
		case Form::NativeCall:
			analyzeNativeCall<kInLoop>(program_.callsites.at(inst.b), inst.a, weight);
			break;
		case Form::IndirectCall:
			use<kInLoop>(inst.b, RegClass::Int, weight);
			analyzeNativeCall<kInLoop>(program_.callsites.at(inst.c), inst.a, weight);
			break;
		case Form::MoveImmediate:
			define<kInLoop>(inst.a, RegClass::Int, weight);
			break;
		case Form::Select: {
			const auto cls = inst.op >= opIndex(Op::SELECT_EQ_f32) ? RegClass::Float : RegClass::Int;
			use<kInLoop>(inst.b, cls, weight);
			if (cls == RegClass::Float || !immediateOf(ImmediateKind::Compare, form.wide, inst.c)) {
				use<kInLoop>(inst.c, cls, weight);
			}
			use<kInLoop>(code.at(word + 1).a, RegClass::None, weight);
			use<kInLoop>(code.at(word + 1).b, RegClass::None, weight);
			define<kInLoop>(inst.a, RegClass::None, weight);
			break;
		}
		case Form::ArithmeticImmediate:
			use<kInLoop>(inst.b, RegClass::Int, weight);
			define<kInLoop>(inst.a, RegClass::Int, weight);
			break;
		case Form::Shift:
			use<kInLoop>(inst.b, RegClass::Int, weight);
			if (!slots_.at(inst.c).constant) {
				use<kInLoop>(inst.c, RegClass::Int, weight);
			}
			define<kInLoop>(inst.a, RegClass::Int, weight);
			break;
		case Form::Arithmetic:
		case Form::Scaled: {
			const bool constant = immediateOperand(inst, form).has_value();
			if (!constant || form.form == Form::Arithmetic) {
				use<kInLoop>(inst.b, RegClass::Int, weight);
			}
			if (!constant || form.form == Form::Scaled) {
				use<kInLoop>(inst.c, RegClass::Int, weight);
			}
			define<kInLoop>(inst.a, RegClass::Int, weight);
			break;
		}
		case Form::Compare:
			use<kInLoop>(inst.a, RegClass::Int, weight);
			if (!immediateOperand(inst, form)) {
				use<kInLoop>(inst.b, RegClass::Int, weight);
			}
			break;
		case Form::Predicate:
			use<kInLoop>(inst.b, RegClass::Int, weight);
			if (!predicateImmediate(inst, form)) {
				use<kInLoop>(inst.c, RegClass::Int, weight);
			}
			define<kInLoop>(inst.a, RegClass::Int, weight);
			break;
		case Form::Store:
			use<kInLoop>(inst.a, RegClass::Int, weight);
			if (!storedImmediate(inst, form)) {
				use<kInLoop>(inst.b, form.isFloat ? RegClass::Float : RegClass::Int, weight);
			}
			if (form.index > IndexKind::Offset) {
				use<kInLoop>(inst.c, RegClass::Int, weight);
			}
			break;
		case Form::Bool:
		case Form::Load:
		case Form::LoadAndAdd:
		case Form::IndexedAddress:
		case Form::Stencil:
			if (inst.op < kOpCount) {
				const auto& operands = kOperands[inst.op];
				useOperand<kInLoop>(inst.b, operands.b, weight);
				useOperand<kInLoop>(inst.c, operands.c, weight);
				if (operands.d.role != OperandRole::None) {
					useOperand<kInLoop>(code.at(word + 1).a, operands.d, weight);
				}
				useOperand<kInLoop>(inst.a, operands.a, weight);
			}
			break;
		}
	}
}

template <bool kInLoop>
void analyzeNativeCall(const CallSite& site, uint16_t dst, float weight) {
	hasExternalCalls_ = true;
	hasHotExternalCalls_ = hasHotExternalCalls_ || weight > 0;
	externalCalls_[position_.max] += kInLoop ? 0 : weight;
	for (size_t i = 0; i < site.argRegs.size(); ++i) {
		use<kInLoop>(site.argRegs[i], i < site.argTypes.size() ? classOf(site.argTypes[i]) : RegClass::None, weight);
	}
	define<kInLoop>(dst, classOf(site.returnType), weight);
}

/// Completes the live ranges: what is live where a loop starts is live until it ends.
void extendRanges() {
	const auto end = static_cast<uint32_t>(fn_->code.size());
	std::sort(backward_.begin(), backward_.end());
	for (auto& slot : slots_) {
		// a slot that is read before the code writes it, in the order of the positions, gets its value in a way
		// that this does not follow
		if (!ordered_ || (slot.first != 0 && slot.firstRead <= slot.first)) {
			slot.first = 0;
			slot.last = end;
			continue;
		}
		// one pass is enough: a loop that extends the range only adds loops with a greater header
		auto loop = std::upper_bound(backward_.begin(), backward_.end(), std::pair {slot.first, ~0u});
		for (; loop != backward_.end() && loop->first <= slot.last; ++loop) {
			slot.last = std::max(slot.last, loop->second);
		}
	}
}

static constexpr uint32_t kIntPinCount = std::size(Registers::kIntPins);
static constexpr uint32_t kPinCount = kIntPinCount + std::size(Registers::kFloatPins);
static bool isCalleeSaved(uint32_t pin) {
	return pin < Registers::kCalleeSavedPins;
}
static constexpr uint32_t kAllIntPins = (1u << kIntPinCount) - 1;
static constexpr uint32_t kAllFloatPins = (1u << kPinCount) - 1 - kAllIntPins;
static constexpr uint32_t kAllCalleeSavedPins = (1u << Registers::kCalleeSavedPins) - 1;
/// Tries the pins of a set until `take` accepts one, those in `last` after the others.
template <class F>
static bool takeOneOf(uint32_t pins, uint32_t last, F&& take) {
	for (uint32_t left : {pins & ~last, pins & last}) {
		for (; left != 0; left &= left - 1) {
			if (take(static_cast<uint32_t>(std::countr_zero(left)))) {
				return true;
			}
		}
	}
	return false;
}

/// The slot that is in a pin over a range of positions, both inclusive.
struct PinnedRange {
	uint32_t first, last;
	uint16_t reg;
};
/// The first range of a pin that ends at `position` or later.
static std::vector<PinnedRange>::iterator rangeFrom(std::vector<PinnedRange>& ranges, uint32_t position) {
	return std::lower_bound(ranges.begin(), ranges.end(), position,
	                        [](const PinnedRange& range, uint32_t at) { return range.last < at; });
}

/// Pins the slots that are used most, as long as that is more often than they have to be saved and loaded again
/// around calls. Slots that are not live at the same time can share a pin. A slot that holds integers at one
/// time and floats at another stays in memory.
void assignPins() {
	for (auto& ranges : pinned_) {
		ranges.clear();
	}
	underPressure_ = false;
	candidates_.clear();
	for (uint32_t reg = 0; reg < slots_.size(); ++reg) {
		const auto& slot = slots_[reg];
		if (slot.uses > 1 && !slot.isMixed()) {
			candidates_.push_back(static_cast<uint16_t>(reg));
		} else {
			underPressure_ = underPressure_ || slot.uses >= kLoopWeight;
		}
	}
	std::sort(candidates_.begin(), candidates_.end(), [&](uint16_t l, uint16_t r) {
		return slots_[l].uses != slots_[r].uses ? slots_[l].uses > slots_[r].uses : l < r;
	});
	if (hasInternalCalls_) {
		std::partial_sum(internalCalls_.begin(), internalCalls_.end(), internalCalls_.begin());
	}
	if (hasExternalCalls_) {
		std::partial_sum(externalCalls_.begin(), externalCalls_.end(), externalCalls_.begin());
	}
	uint32_t full = 0; // the pins that hold one slot all the time
	const auto positionEnd = static_cast<uint32_t>(fn_->code.size());
	for (const auto reg : candidates_) {
		auto& slot = slots_[reg];
		// the calls while it is live, except for those that read it last or write it first
		const auto callsOf = [&](const std::vector<float>& calls) {
			return slot.last > slot.first + 1 ? calls[slot.last - 1] - calls[slot.first] : 0.0f;
		};
		const float perCall = slot.written ? 2.0f : 1.0f;
		const float worth = slot.uses - 1 - perCall * callsOf(internalCalls_);
		const float external = perCall * callsOf(externalCalls_);
		if (worth <= 0) {
			continue;
		}
		// the pins that survive calls go to the slots that need that
		const uint32_t pins = (slot.isFloat() ? kAllFloatPins : kAllIntPins) & ~full;
		const PinnedRange range {slot.first, slot.last, reg};
		takeOneOf(worth > external ? pins : pins & kAllCalleeSavedPins, external > 0 ? 0 : kAllCalleeSavedPins,
		          [&](uint32_t pin) {
			          if (!pinOver(pinned_[pin], range)) {
				          return false;
			          }
			          full |= uint32_t {range.first == 0 && range.last >= positionEnd} << pin;
			          slot.pinIsFloat = slot.isFloat();
			          slot.pin = registerOf(pin);
			          return true;
		          });
		underPressure_ = underPressure_ || (slot.pin == kNoPin && slot.uses >= kLoopWeight);
	}
}
static MachineReg registerOf(uint32_t pin) {
	return pin < kIntPinCount ? Registers::kIntPins[pin] : Registers::kFloatPins[pin - kIntPinCount];
}
/// Adds a range to those of a pin, unless it overlaps one of them.
static bool pinOver(std::vector<PinnedRange>& ranges, const PinnedRange& range) {
	const auto next = rangeFrom(ranges, range.first);
	if (next != ranges.end() && next->first <= range.last) {
		return false;
	}
	ranges.insert(next, range);
	return true;
}
