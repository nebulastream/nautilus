// A part of Conversion.cpp, which includes it in the middle of `FunctionConverter`: the SSA function is written out.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- emission ---------------------------------------------------------------------------------------------------

void FunctionConverter::appendBranchArgs(uint32_t edge) {
	const auto to = dynEdges_[edge].to;
	if (!states_[to].emitted) {
		list_.push_back(0);
		return;
	}
	const auto countAt = list_.size();
	list_.push_back(0);
	for (auto phi = states_[to].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
		if (fwd_[phi] != NONE || !marked_[phi]) {
			continue;
		}
		const auto ops = opsOf(phi);
		const uint32_t slot = edgeSlot_[edge];
		list_.push_back(slot < ops.size() ? finalRef(ops[slot]) : NONE);
	}
	list_[countAt] = static_cast<uint32_t>(list_.size() - countAt - 1);
}

void FunctionConverter::mergeBlocks() {
	const bool debug = pre().hasDebugData();
	// copies [begin, end) of the bodies down to `at`, or to the end of the array
	const auto moveBody = [&](uint32_t at, uint32_t begin, uint32_t end) {
		if (at + (end - begin) > bodyAll_.size()) {
			bodyAll_.resize(at + (end - begin));
			if (debug) {
				bodySrc_.resize(at + (end - begin));
			}
		}
		for (uint32_t k = begin; k < end; ++k, ++at) {
			bodyAll_[at] = bodyAll_[k];
			if (debug) {
				bodySrc_[at] = bodySrc_[k];
			}
		}
	};
	size_t kept = 0;
	uint32_t previous = NONE; // the block before in the order, and the one that holds its instructions
	uint32_t holder = NONE;
	uint32_t sourceEnd = NONE; // where the body of the block before ended before it moved
	const auto hasPhi = [&](uint32_t b) {
		for (auto phi = states_[b].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
			if (fwd_[phi] == NONE) {
				return true;
			}
		}
		return false;
	};
	for (const auto b : emitOrder_) {
		auto& state = states_[b];
		// (the layout keeps a block and its only successor together, if nothing else enters that)
		const uint32_t begin = state.bodyBegin, bodyEnd = state.bodyEnd;
		if (state.incomingCount == 1 && previous != NONE && dynEdges_[incomingEdge(b, 0)].from == previous &&
		    temps_[bodyAll_[states_[holder].bodyEnd - 1]].inst.op == static_cast<uint16_t>(Op::Br) && !hasPhi(b)) {
			auto& to = states_[holder];
			if (begin != sourceEnd && to.bodyEnd != bodyAll_.size()) {
				// Folded branches changed the order of the blocks, and the bodies between the two belong to others:
				// the merged body moves to the end, where it can grow.
				const uint32_t at = static_cast<uint32_t>(bodyAll_.size());
				moveBody(at, to.bodyBegin, to.bodyEnd);
				to.bodyEnd = at + (to.bodyEnd - to.bodyBegin);
				to.bodyBegin = at;
			}
			--to.bodyEnd; // the jump
			moveBody(to.bodyEnd, begin, bodyEnd);
			to.bodyEnd += bodyEnd - begin;
			++stats().mergedBlocks;
		} else {
			emitOrder_[kept++] = b;
			holder = b;
		}
		previous = b;
		sourceEnd = bodyEnd;
	}
	emitOrder_.resize(kept);
}

template <bool Extensions>
void FunctionConverter::emit() {
	Builder builder(out());
	builder.setTrackUses(false); // nobody asks for the use counts here
	emitOrder_.clear();
	if (graphChanged_) {
		// Folded branches and dropped blocks changed the graph: a block that the static graph put into a loop may no
		// longer reach its latch and must leave the loop's range. The layout is computed again on the live edges.
		// (Without them the live edges are the static ones, and so is the layout.)
		liveSucc_.start.assign(n_ + 2, 0);
		livePred_.start.assign(n_ + 2, 0);
		for (const auto& edge : dynEdges_) {
			++liveSucc_.start[edge.from + 2];
			++livePred_.start[edge.to + 2];
		}
		for (uint32_t b = 0; b < n_; ++b) {
			liveSucc_.start[b + 2] += liveSucc_.start[b + 1];
			livePred_.start[b + 2] += livePred_.start[b + 1];
		}
		liveSucc_.items.resize(dynEdges_.size());
		livePred_.items.resize(dynEdges_.size());
		for (const auto& edge : dynEdges_) {
			liveSucc_.items[liveSucc_.start[edge.from + 1]++] = edge.to;
			livePred_.items[livePred_.start[edge.to + 1]++] = edge.from;
		}
		liveSucc_.start.resize(n_ + 1);
		livePred_.start.resize(n_ + 1);
		liveCfg_.compute(n_, liveSucc_, livePred_);
		emitOrder_.assign(liveCfg_.layout.begin(), liveCfg_.layout.end());
	} else {
		for (auto b : cfg_.layout) {
			if (states_[b].visited) {
				emitOrder_.push_back(b);
			}
		}
	}
	if (optimize_) {
		mergeBlocks();
	}
	for (uint32_t i = 0; i < emitOrder_.size(); ++i) {
		layoutIndex_[emitOrder_[i]] = i;
		states_[emitOrder_[i]].emitted = true;
	}
	auto bodyOf = [&](uint32_t b) {
		return std::span<const uint32_t>(bodyAll_.data() + states_[b].bodyBegin,
		                                 states_[b].bodyEnd - states_[b].bodyBegin);
	};

	// ---- the refold sweep: phis that became trivial when their loop was sealed leave instructions behind that now
	// have constant or equal operands; a few sweeps over the emitted blocks fold them. Without a forwarded phi no
	// operand resolves to anything but what the instruction saw when it was made, so there is nothing to refold; and
	// an instruction whose operands still resolve to themselves simplifies to what it simplified to then.
	if (optimize_ && phisForwarded_ != 0) {
		for (uint32_t sweep = 0; sweep < MaxRefoldSweeps; ++sweep) {
			uint32_t changed = 0;
			for (auto b : emitOrder_) {
				for (auto t : bodyOf(b)) {
					auto& temp = temps_[t];
					if (fwd_[t] != NONE || temp.kind != Kind::Inst) {
						continue;
					}
					const auto* info = coreOpInfo(temp.inst.op);
					if constexpr (Extensions) {
						if (info == nullptr) {
							changed += refoldExtension(t);
							continue;
						}
					}
					if (!(info->flags & OpPure)) {
						continue;
					}
					Inst ni = temp.inst;
					if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
						ni.a = resolve(ni.a);
					}
					if (info->b == OperandKind::Value) {
						ni.b = resolve(ni.b);
					}
					if (info->c == OperandKind::Value) {
						ni.c = resolve(ni.c);
					}
					if (ni.a == temp.inst.a && ni.b == temp.inst.b && ni.c == temp.inst.c) {
						continue;
					}
					if (Ref folded = simplify(ni); folded != NONE && folded != t) {
						fwd_[t] = folded;
						++changed;
						++stats().refoldedInsts;
					} else {
						temp.inst = ni;
					}
				}
			}
			++stats().refoldSweeps;
			if (changed == 0) {
				break;
			}
		}
	}

	// ---- the dead-value sweep (§3.3): mark from the roots, drop what is not reached --------------------------------
	marked_.assign(temps_.size(), 0);
	markWork_.clear();
	auto mark = [&](Ref r) {
		r = resolve(r);
		if (isTemp(r) && !marked_[r]) {
			marked_[r] = 1;
			markWork_.push_back(r);
		}
	};
	if (optimize_) {
		for (auto b : emitOrder_) {
			for (auto p = states_[b].phiHead; p != NONE; p = phiOf(p).nextInBlock) {
				if (temps_[p].kind == Kind::Param) {
					mark(p);
				}
			}
			for (auto t : bodyOf(b)) {
				const auto& inst = temps_[t].inst;
				const auto* info = coreOpInfo(inst.op);
				if constexpr (Extensions) {
					if (info == nullptr) {
						if (!isPureExtension(extensionInfo(inst.op))) {
							mark(t);
						}
						continue;
					}
				}
				const bool checkedDivision =
				    (inst.op == static_cast<uint16_t>(Op::Div) || inst.op == static_cast<uint16_t>(Op::Rem)) &&
				    nir::isChecked(inst.flags);
				if ((info->flags & (OpTerminator | OpEffect)) || checkedDivision) {
					mark(t);
				}
			}
		}
		if (countExceptions_) {
			// the exception handling of the calls and checked divisions that are emitted (they are effects, so never
			// dead); a separate walk, run only when the statistics ask for it
			uint32_t callSites = 0, mayUnwind = 0, withPad = 0, thunks = 0, importThunks = 0, checkedDivisions = 0;
			for (auto b : emitOrder_) {
				for (auto t : bodyOf(b)) {
					const auto& inst = temps_[t].inst;
					const bool checkedDivision =
					    (inst.op == static_cast<uint16_t>(Op::Div) || inst.op == static_cast<uint16_t>(Op::Rem)) &&
					    nir::isChecked(inst.flags);
					if (inst.op == static_cast<uint16_t>(Op::Call) ||
					    inst.op == static_cast<uint16_t>(Op::CallIndirect)) {
						const auto& call = calls_[temps_[t].aux];
						++callSites;
						if (call.unwind != NO_UNWIND) {
							++mayUnwind;
							withPad += call.usesPad;
							if (inst.op == static_cast<uint16_t>(Op::CallIndirect)) {
								++thunks;
							} else {
								const auto kind = static_cast<CalleeKind>(callees()[inst.a].kind);
								thunks += kind == CalleeKind::External || kind == CalleeKind::Intrinsic;
								importThunks += kind == CalleeKind::Imported;
							}
						}
					} else if (checkedDivision) {
						++checkedDivisions;
					}
				}
			}
			stats().callSites += callSites;
			stats().mayUnwindCallSites += mayUnwind;
			stats().cleanupCallSites += withPad;
			stats().captureThunks += thunks;
			stats().mlirThunks += importThunks;
			stats().checkedDivisions += checkedDivisions;
		}
		while (!markWork_.empty()) {
			auto x = markWork_.back();
			markWork_.pop_back();
			const auto& temp = temps_[x];
			if (temp.kind == Kind::Phi) {
				for (auto op : opsOf(x)) {
					mark(op);
				}
				continue;
			}
			if (temp.kind != Kind::Inst) {
				continue;
			}
			const auto* info = coreOpInfo(temp.inst.op);
			if constexpr (Extensions) {
				if (info == nullptr) {
					Inst copy = temp.inst;
					forEachExtensionRef(copy, payloadOf(temp).data(), mark);
					continue;
				}
			}
			if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
				mark(temp.inst.a);
			}
			if (info->b == OperandKind::Value) {
				mark(temp.inst.b);
			}
			if (info->c == OperandKind::Value) {
				mark(temp.inst.c);
			}
			if (hasCallInfo(temp)) {
				const auto& call = calls_[temp.aux];
				for (uint32_t i = 0; i < call.listCount; ++i) {
					mark(words_[call.list + i]);
				}
				if (call.usesPad) {
					for (const auto& entry : pads_[call.unwind].entries) {
						mark(entry.second);
					}
				}
			}
		}
	} else {
		std::fill(marked_.begin(), marked_.end(), 1);
	}

	// the ids of the live phis and instructions
	finalId_.assign(temps_.size(), NONE);
	uint32_t next = 0;
	for (auto b : emitOrder_) {
		uint32_t live = 0;
		for (auto phi = states_[b].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
			if (fwd_[phi] != NONE) {
				continue;
			}
			if (!marked_[phi]) {
				++stats().deadValues;
				continue;
			}
			++live;
			finalId_[phi] = next++;
		}
		states_[b].finalPhis = live;
		for (auto t : bodyOf(b)) {
			if (!marked_[t]) {
				++stats().deadValues;
				continue;
			}
			finalId_[t] = next++;
		}
	}
	const uint32_t blockCount = static_cast<uint32_t>(emitOrder_.size());

	// landing pads are numbered by their first use among the instructions that are emitted
	padBlock_.assign(pads_.size(), NONE);
	padOrder_.clear();
	auto padOf = [&](uint32_t pad) {
		if (padBlock_[pad] == NONE) {
			padBlock_[pad] = blockCount + static_cast<uint32_t>(padOrder_.size());
			padOrder_.push_back(pad);
		}
		return padBlock_[pad];
	};

	// every instruction but those of the landing pads, and the argument lists of calls and branches
	builder.reserve(next, words_.size() + 4 * static_cast<size_t>(blockCount));
	auto signature = rec_->signature;
	builder.beginFunction(rec_->nameId, signature, static_cast<Visibility>(rec_->visibility), Level::SSA, rec_->attrs);
	for (const auto& a : pre().functionAllocas(f_)) {
		builder.addAlloca(a.size, a.align);
	}
	// Debug data (D14): the region of an instruction is that of the pre-SSA block it was emitted from. The sections are
	// parallel to `insts`, so they grow with every block; a function that is not in a region keeps NONE.
	const bool debug = pre().hasDebugData();
	auto& debugRegions = out().debugInstRegions;
	const auto regionOfBlock = [&](uint32_t b) {
		return blocks_[b].count == 0 ? NONE : pre().regionOf(f_, pre().extra[blocks_[b].first]);
	};
	// an instruction is in the region its pre-SSA instruction was recorded in; a block parameter, in that of its block
	const auto setRegion = [&](uint32_t region) {
		debugRegions.resize(out().insts.size(), region);
	};
	// likewise its location; a block parameter has none
	const bool locations = !pre().debugInstLocations.empty();
	auto& debugLocations = out().debugInstLocations;
	// The attributes of a loop stay with its header (13 §4.3.1). A header whose back edges folded away heads no loop
	// any more: its attributes go, so that they do not describe a loop that a later change of the graph makes of it.
	const Layout& finalCfg = graphChanged_ ? liveCfg_ : cfg_;
	if (!loopNotes_.empty()) {
		// What the body of a loop said about it goes to the header the loop has now. The blocks were converted in
		// layout order, and the notes of one loop are combined in the order of the blocks.
		loopSaid_.assign(n_, 0);
		std::stable_sort(loopNotes_.begin(), loopNotes_.end(),
		                 [](const LoopNote& a, const LoopNote& b) { return a.block < b.block; });
		for (const auto& note : loopNotes_) {
			if (const auto header = finalCfg.innermostLoop(note.block); header != NONE) {
				loopSaid_[header] = loopAttributesWith(loopSaid_[header], note.attributes);
			}
		}
	}
	for (uint32_t li = 0; li < emitOrder_.size(); ++li) {
		const auto b = emitOrder_[li];
		uint32_t loop = 0;
		if (finalCfg.isHeader(b)) {
			loop = loopNotes_.empty() ? blocks_[b].loop : loopAttributesWith(blocks_[b].loop, loopSaid_[b]);
		}
		builder.beginBlock(static_cast<uint16_t>(states_[b].finalPhis), 0, loop);
		++stats().blocks;
		uint32_t position = 0;
		for (auto phi = states_[b].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
			if (fwd_[phi] != NONE || !marked_[phi]) {
				continue;
			}
			Ref id = builder.emit(Op::BlockArg, temps_[phi].type, 0, position++);
			assert(id == finalId_[phi]);
			(void) id;
			if (debug) {
				setRegion(regionOfBlock(b));
			}
			if (temps_[phi].kind == Kind::Phi) {
				++stats().phis;
			}
		}
		const auto body = bodyOf(b);
		for (size_t position_ = 0; position_ < body.size(); ++position_) {
			const auto t = body[position_];
			if (!marked_[t]) {
				continue;
			}
			auto& temp = temps_[t];
			Inst inst = temp.inst;
			const auto op = static_cast<Op>(inst.op);
			const auto* info = coreOpInfo(inst.op);
			if (Extensions && info == nullptr) {
				const auto payload = payloadOf(temp);
				list_.assign(payload.begin(), payload.end());
				forEachExtensionRef(inst, list_.data(), [&](uint32_t& r) { r = finalRef(r); });
				if (!payload.empty()) {
					inst.c = out().addExtra(list_);
				}
			} else {
				if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
					inst.a = finalRef(inst.a);
				}
				if (info->b == OperandKind::Value) {
					inst.b = finalRef(inst.b);
				}
				if (info->c == OperandKind::Value) {
					inst.c = finalRef(inst.c);
				}
			}
			auto unwindWord = [&](const Temp& tmp) {
				const auto& call = calls_[tmp.aux];
				return call.usesPad ? padOf(call.unwind) : call.unwind;
			};
			switch (op) {
			case Op::Div:
			case Op::Rem:
				if (nir::isChecked(inst.flags)) {
					inst.c = unwindWord(temp);
				}
				break;
			case Op::Call:
			case Op::CallIndirect: {
				const auto& call = calls_[temp.aux];
				list_.clear();
				list_.push_back(call.listCount);
				for (uint32_t i = 0; i < call.listCount; ++i) {
					list_.push_back(finalRef(words_[call.list + i]));
				}
				list_.push_back(unwindWord(temp));
				appendWords(list_, words_.data() + call.tail, call.tailCount);
				inst.c = out().addExtra(list_);
				break;
			}
			case Op::Br: {
				auto target = layoutIndex_[inst.a];
				list_.clear();
				appendBranchArgs(temp.aux);
				inst.a = target;
				inst.c = out().addExtra(list_);
				break;
			}
			case Op::CondBr: {
				auto probability = inst.c;
				list_.clear();
				list_.push_back(probability);
				appendBranchArgs(temp.aux); // [prob, trueArgc, trueArgs...]
				list_.push_back(layoutIndex_[dynEdges_[temp.aux + 1].to]);
				appendBranchArgs(temp.aux + 1);
				inst.b = layoutIndex_[inst.b];
				inst.c = out().addExtra(list_);
				break;
			}
			default:
				break;
			}
			Ref id = builder.emit(inst);
			assert(id == finalId_[t]);
			(void) id;
			++stats().instructions;
			if (debug) {
				const auto source = bodySrc_[states_[b].bodyBegin + position_];
				setRegion(pre().regionOf(f_, source));
				if (locations) {
					debugLocations.resize(out().insts.size() - 1, NONE);
					debugLocations.push_back(pre().locationOf(f_, source));
				}
			}
		}
		if (debug) {
			setRegion(regionOfBlock(b));
		}
	}
	// landing pads, in the order of their first reference
	for (auto padIndex : padOrder_) {
		const auto& pad = pads_[padIndex];
		builder.beginBlock(0, BLOCK_LANDING_PAD);
		++stats().blocks;
		++stats().landingPads;
		for (const auto& [callee, address] : pad.entries) {
			uint32_t list[] = {1, finalRef(address), NO_UNWIND, NONE};
			builder.emit(Op::Call, TypeId::Void, 0, callee, 0, out().addExtra(list));
			++stats().instructions;
		}
		builder.emit(Op::Resume, TypeId::Void, 0);
		++stats().instructions;
	}
	builder.endFunction();
	if (debug) {
		debugRegions.resize(out().insts.size(), NONE);
		out().debugInstLocations.resize(out().insts.size(), NONE);
	}
	++stats().functions;
}
