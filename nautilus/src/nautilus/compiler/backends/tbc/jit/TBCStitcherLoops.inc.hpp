// A part of TBCStitcher.cpp, which includes it in the middle of `Stitcher`: loops with pins of their own.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- loops with pins of their own -------------------------------------------------------------------------------
//
// A pin holds its slot for the whole function, so what several hot loops use may not fit although each of them
// needs only a few slots. Such a loop gets an assignment of its own. The slots whose place in the loop is another
// one go through the frame on the edges that enter and leave it: at the header, which has a second address for
// branches from outside, behind the last instruction, and in code out of line for the other exits. (Linear scan
// splits the live ranges at the boundaries of loops for the same reason, and resolves the edges in the same way.)
//
// These loops do not contain each other: of the loops of a nest, the one is chosen that saves most accesses of the
// frame, or several next to each other in it. A function whose hot slots all have a pin does not get here.

/// A slot that is somewhere else in a loop. The place that is not in effect is here, the other one in `slots_`.
struct MovedSlot {
	uint16_t reg;
	MachineReg pin;
	bool pinIsFloat;
	bool written; // in the loop
};
struct LoopPins {
	uint32_t begin = 0, end = 0;  // words
	uint32_t first = 0, last = 0; // positions
	uint32_t entry = 0;           // offset of the code that enters the loop
	float gain = 0;               // accesses of the frame that it saves
	std::vector<MovedSlot> moved;
	size_t crossing = 0; // the first ones of `moved` that are live before or behind the loop, too
	std::array<std::vector<PinnedRange>, kPinCount> pinned;
};
/// How much more often a loop runs than the code around it, as in `weight_`.
static constexpr float kLoopWeight = 8;

void assignLoopPins() {
	loops_.clear();
	crossings_.clear();
	currentLoop_ = nullptr;
	if (!underPressure_ || !ordered_ || backward_.empty()) {
		return;
	}
	const auto& code = fn_->code;
	const uint32_t cold = std::min(fn_->coldStart, static_cast<uint32_t>(code.size()));
	loopSlots_.assign(slots_.size(), SlotInfo {});
	touched_.clear();
	std::sort(regions_.begin(), regions_.end(), [&](const ColdRegion& l, const ColdRegion& r) {
		return positions_[l.begin].min < positions_[r.begin].min;
	});
	// in the order of their headers, so that a loop is in front of those in it
	size_t budget = code.size() * 8; // of words to look at, for deep nests
	for (uint32_t word = 0; word < cold; ++word) {
		if (loopEnd_[word] == 0) {
			continue;
		}
		LoopPins loop;
		loop.begin = word;
		loop.first = word + 1;
		loop.last = loopEnd_[word];
		loop.end = loop.last - 1 + opWords(code[loop.last - 1].op);
		if (loop.end > cold || budget < loop.end - loop.begin) {
			continue;
		}
		budget -= loop.end - loop.begin;
		assignPinsIn(loop);
		if (loop.gain > 0) {
			loops_.push_back(std::move(loop));
		}
	}
	chooseLoops();
	dropEnteredLoops();
	for (const auto& loop : loops_) {
		for (const auto& moved : loop.moved) {
			slots_[moved.reg].inFrame = slots_[moved.reg].inFrame || moved.pin == kNoPin;
		}
	}
}

/// The accesses of the frame that a pin saves in a range of positions.
float worthIn(const SlotInfo& used, const PinnedRange& range, bool native) const {
	const auto callsOf = [&](const std::vector<float>& calls) {
		return calls[range.last] - calls[range.first - 1];
	};
	const float perCall = slots_[range.reg].written ? 2.0f : 1.0f;
	return used.uses - perCall * (callsOf(internalCalls_) + (native ? callsOf(externalCalls_) : 0.0f));
}

bool isLiveAt(uint16_t reg, uint32_t first, uint32_t last) const {
	return slots_[reg].first <= first && slots_[reg].last >= last;
}

/// The same as `assignPins` for what the loop uses.
void assignPinsIn(LoopPins& loop) {
	for (const auto reg : touched_) {
		loopSlots_[reg] = SlotInfo {};
	}
	touched_.clear();
	analyzeCode<true>(loop.begin, loop.end);
	auto region = std::lower_bound(
	    regions_.begin(), regions_.end(), loop.first,
	    [&](const ColdRegion& region, uint32_t position) { return positions_[region.begin].min < position; });
	for (; region != regions_.end() && positions_[region->begin].min <= loop.last; ++region) {
		if (positions_[region->begin].max <= loop.last) {
			analyzeCode<true>(region->begin, region->end);
		}
	}

	const float outside = weight_[loop.begin] / kLoopWeight;
	float unpinned = 0;
	uint32_t busy = 0; // the pins whose slots the loop uses
	for (const auto reg : touched_) {
		if (slots_[reg].pin == kNoPin) {
			unpinned += loopSlots_[reg].uses;
		} else {
			busy |= 1u << pinOf(slots_[reg]);
		}
	}
	if (unpinned <= outside) {
		return;
	}
	std::sort(touched_.begin(), touched_.end(), [&](uint16_t l, uint16_t r) {
		return loopSlots_[l].uses != loopSlots_[r].uses ? loopSlots_[l].uses > loopSlots_[r].uses : l < r;
	});
	float gain = 0;
	uint32_t full = 0; // the pins that hold one slot in all of the loop
	for (const auto reg : touched_) {
		auto& used = loopSlots_[reg];
		const auto& slot = slots_[reg];
		const PinnedRange range {std::max(slot.first, loop.first), std::min(slot.last, loop.last), reg};
		const uint32_t old = slot.pin == kNoPin ? kPinCount : pinOf(slot);
		const float worth[] = {worthIn(used, range, true), worthIn(used, range, false)}; // by isCalleeSaved
		if (old != kPinCount) {
			gain -= worth[isCalleeSaved(old)];
		}
		if (used.isMixed()) {
			continue;
		}
		const bool isFloat = used.isFloat() || (used.classes == 0 && slot.isFloat() && !slot.isMixed());
		const float moves =
		    outside * ((slot.first < loop.first ? 1.0f : 0.0f) + (used.written && slot.last > loop.last ? 1.0f : 0.0f));
		const auto take = [&](uint32_t pin) {
			const float saved = worth[isCalleeSaved(pin)];
			if (saved <= (pin == old ? 0.0f : moves) || !pinOver(loop.pinned[pin], range)) {
				return false;
			}
			full |= uint32_t {range.first == loop.first && range.last == loop.last} << pin;
			used.pin = registerOf(pin);
			used.pinIsFloat = isFloat;
			gain += saved;
			return true;
		};
		if ((old != kPinCount && isFloat == slot.pinIsFloat && take(old)) || std::max(worth[0], worth[1]) <= moves) {
			continue;
		}
		const bool crossesCalls = externalCalls_[range.last] > externalCalls_[range.first - 1];
		const uint32_t pins = (isFloat ? kAllFloatPins : kAllIntPins) & ~full;
		const uint32_t last = crossesCalls ? 0 : kAllCalleeSavedPins;
		// the slots that the loop does not use make room first
		if (!takeOneOf(pins & ~busy, last, take)) {
			takeOneOf(pins & busy, last, take);
		}
	}
	const auto move = [&](uint16_t reg, const SlotInfo& used) {
		const auto& slot = slots_[reg];
		loop.moved.push_back({reg, used.pin, used.pinIsFloat, used.written});
		if (isLiveAt(reg, loop.first, loop.first)) {
			gain -= outside * ((slot.pin != kNoPin && slot.written) + (used.pin != kNoPin));
		}
		if (slot.last > loop.last) {
			gain -= outside * ((used.pin != kNoPin && used.written) + (slot.pin != kNoPin));
		}
	};
	for (const auto reg : touched_) {
		if (loopSlots_[reg].pin != slots_[reg].pin ||
		    (slots_[reg].pin != kNoPin && loopSlots_[reg].pinIsFloat != slots_[reg].pinIsFloat)) {
			move(reg, loopSlots_[reg]);
		}
	}
	// what is live through the loop stays where it is if the pin is free
	for (uint32_t pin = 0; pin < kPinCount; ++pin) {
		for (auto range = rangeFrom(pinned_[pin], loop.first); range != pinned_[pin].end() && range->first <= loop.last;
		     ++range) {
			if (loopSlots_[range->reg].first == ~0u &&
			    !pinOver(loop.pinned[pin],
			             {std::max(range->first, loop.first), std::min(range->last, loop.last), range->reg})) {
				move(range->reg, SlotInfo {});
			}
		}
	}
	// An edge into or out of the loop only looks at the slots that are live across its boundaries. There are at
	// most twice as many of them as pins, whereas `moved` grows with the loop.
	loop.crossing = static_cast<size_t>(std::partition(loop.moved.begin(), loop.moved.end(),
	                                                   [&](const MovedSlot& moved) {
		                                                   return slots_[moved.reg].first < loop.first ||
		                                                          slots_[moved.reg].last > loop.last;
	                                                   }) -
	                                    loop.moved.begin());
	loop.gain = gain;
}
static uint32_t pinOf(const SlotInfo& slot) {
	if (slot.pinIsFloat) {
		return kIntPinCount + static_cast<uint32_t>(std::find(std::begin(Registers::kFloatPins),
		                                                      std::end(Registers::kFloatPins), slot.pin) -
		                                            std::begin(Registers::kFloatPins));
	}
	return static_cast<uint32_t>(std::find(std::begin(Registers::kIntPins), std::end(Registers::kIntPins), slot.pin) -
	                             std::begin(Registers::kIntPins));
}

/// Of the loops of a nest, keeps the outer one or those in it, whatever saves more.
void chooseLoops() {
	best_.assign(loops_.size(), 0.0f);
	for (size_t i = loops_.size(); i-- > 0;) {
		float inner = 0;
		for (size_t j = i + 1; j < loops_.size() && loops_[j].begin < loops_[i].end;) {
			inner += best_[j];
			const uint32_t end = loops_[j].end;
			do {
				++j;
			} while (j < loops_.size() && loops_[j].begin < end);
		}
		best_[i] = std::max(inner, loops_[i].gain);
		if (inner >= loops_[i].gain) {
			loops_[i].gain = 0;
		}
	}
	uint32_t end = 0;
	std::erase_if(loops_, [&](const LoopPins& loop) {
		if (loop.gain <= 0 || loop.begin < end) {
			return true;
		}
		end = loop.end;
		return false;
	});
}

/// A loop that is entered other than at its header cannot have pins of its own.
void dropEnteredLoops() {
	if (loops_.empty()) {
		return;
	}
	entered_.clear();
	const auto& code = fn_->code;
	for (uint32_t word = 0; word < code.size(); word += opWords(code[word].op)) {
		forEachTarget(word, [&](uint32_t target) {
			const auto* loop = loopOf(target);
			if (loop != nullptr && target != loop->begin && loop != loopOf(word)) {
				entered_.push_back(loop->begin);
			}
		});
	}
	std::erase_if(loops_, [&](const LoopPins& loop) {
		return std::find(entered_.begin(), entered_.end(), loop.begin) != entered_.end();
	});
}

/// The loop with pins of its own that a word is in. Cold code belongs to the one that all branches come from which
/// lead to it.
LoopPins* loopOf(uint32_t word) {
	const auto [min, max] = positions_[word];
	const auto next = std::upper_bound(loops_.begin(), loops_.end(), min,
	                                   [](uint32_t position, const LoopPins& loop) { return position < loop.first; });
	if (next == loops_.begin()) {
		return nullptr;
	}
	auto& loop = *std::prev(next);
	// (the second word of the last instruction has a position behind the loop, but nothing asks for it)
	return max <= loop.last ? &loop : nullptr;
}

std::span<const MovedSlot> crossingSlots(const LoopPins& loop) const {
	return {loop.moved.data(), loop.crossing};
}
/// Puts the places in a loop into effect, or those outside of it again.
void switchPlaces(LoopPins& loop) {
	for (auto& moved : loop.moved) {
		std::swap(slots_[moved.reg].pin, moved.pin);
		std::swap(slots_[moved.reg].pinIsFloat, moved.pinIsFloat);
	}
	std::swap(pinned_, loop.pinned);
}
void enterLoop(LoopPins& loop) {
	loop.entry = code_.size();
	for (const auto& moved : crossingSlots(loop)) {
		if (slots_[moved.reg].written && isLiveAt(moved.reg, loop.first, loop.first)) {
			writeBack(moved.reg);
		}
	}
	switchPlaces(loop);
	loadMoved(loop, positions_[loop.begin]);
}
/// From the places in the loop to those outside of it, which are in effect, on an edge to `target`.
void leaveLoop(const LoopPins& loop, uint32_t target) {
	const auto [first, last] = positions_[target];
	for (const auto& moved : crossingSlots(loop)) {
		if (moved.written && isLiveAt(moved.reg, first, last)) {
			writeBack(moved.reg, moved.pin, moved.pinIsFloat);
		}
	}
	loadMoved(loop, positions_[target]);
}

void loadMoved(const LoopPins& loop, Position target) {
	for (const auto& moved : crossingSlots(loop)) {
		if (isLiveAt(moved.reg, target.min, target.max)) {
			loadPin(moved.reg);
		}
	}
}

/// Between two instructions: enters or leaves a loop.
void changeLoop(uint32_t word, uint32_t previous) {
	auto* loop = loopOf(word);
	if (loop == currentLoop_) {
		return;
	}
	if (currentLoop_ != nullptr) {
		const bool fallsThrough = !endsControlFlow(previous) ||
		                          (static_cast<Op>(fn_->code[previous].op) == Op::JMP && targetOf(previous) == word);
		switchPlaces(*currentLoop_);
		if (fallsThrough) {
			leaveLoop(*currentLoop_, word);
		}
	}
	if (loop != nullptr) {
		if (word == loop->begin) {
			enterLoop(*loop);
		} else {
			switchPlaces(*loop); // cold code, which only branches in the loop lead to
		}
	}
	currentLoop_ = loop;
}

/// Completes the branches into and out of loops.
void emitCrossings() {
	if (currentLoop_ != nullptr) {
		switchPlaces(*currentLoop_);
		currentLoop_ = nullptr;
	}
	for (const auto& [field, target, from] : crossings_) {
		const auto* to = loopOf(target);
		if (from == nullptr) {
			emit_.patchJump(field, to->entry);
			continue;
		}
		emit_.patchJump(field, code_.size());
		leaveLoop(*from, target);
		emit_.patchJump(emit_.jump(), to != nullptr ? to->entry : words_[target]);
	}
}
