#include "nautilus/passes/Cfg.hpp"
#include <algorithm>

namespace nautilus::passes {

using nir::NONE;
using nir::Op;

Cfg::Cfg(const MutableFunction& fn) {
	const auto n = static_cast<uint32_t>(fn.blocks.size());
	const auto index = fn.blockIndex();
	succs.clear();
	for (const auto& block : fn.blocks) {
		if (!block.isPad()) {
			forEachSuccessor(block, [&](uint32_t uid) {
				if (const uint32_t t = index[uid]; t != NONE && !fn.blocks[t].isPad()) {
					succs.items.push_back(t);
				}
			});
		}
		succs.endList();
	}
	preds.invert(n, succs);
	order_.compute(n, succs);
	dominators_.compute(order_, preds);
}

LoopNest::LoopNest(const Cfg& cfg) {
	const uint32_t n = cfg.size();
	loopOf.assign(n, NONE);
	std::vector<uint32_t> outermost; // per loop a loop around it on the way to its outermost one so far
	const auto outermostOf = [&](uint32_t l) {
		while (outermost[l] != l) {
			outermost[l] = outermost[outermost[l]];
			l = outermost[l];
		}
		return l;
	};
	// the headers from the last in reverse post-order on, so that a loop is found after the loops in it, which are then
	// passed as a whole
	std::vector<uint32_t> work;
	for (size_t i = cfg.rpo.size(); i-- > 0;) {
		const uint32_t h = cfg.rpo[i];
		work.clear();
		for (const uint32_t p : cfg.preds[h]) {
			if (cfg.dominates(h, p)) {
				work.push_back(p);
			}
		}
		if (work.empty()) {
			continue;
		}
		const auto l = static_cast<uint32_t>(loops.size());
		auto& loop = loops.emplace_back();
		loop.header = h;
		loop.latches = work;
		outermost.push_back(l);
		loopOf[h] = l;
		while (!work.empty()) {
			const uint32_t b = work.back();
			work.pop_back();
			uint32_t from = b;
			if (loopOf[b] == NONE) {
				loopOf[b] = l;
			} else {
				const uint32_t inner = outermostOf(loopOf[b]);
				if (inner == l) {
					continue;
				}
				outermost[inner] = l;
				loops[inner].parent = l;
				from = loops[inner].header;
			}
			for (const uint32_t p : cfg.preds[from]) {
				if (cfg.reachable(p)) {
					work.push_back(p);
				}
			}
		}
	}
	const auto count = static_cast<uint32_t>(loops.size());
	first_.assign(count, 0);
	size_.assign(count, 0);
	for (uint32_t l = 0; l < count; ++l) {
		++size_[l];
		if (loops[l].parent != NONE) {
			size_[loops[l].parent] += size_[l];
		}
	}
	std::vector<uint32_t> next(count, 0);
	uint32_t roots = 0;
	for (uint32_t l = count; l-- > 0;) {
		auto& from = loops[l].parent == NONE ? roots : next[loops[l].parent];
		first_[l] = from;
		from += size_[l];
		next[l] = first_[l] + 1;
	}
	for (uint32_t b = 0; b < n; ++b) {
		for (uint32_t l = loopOf[b]; l != NONE; l = loops[l].parent) {
			loops[l].body.push_back(b);
		}
	}
	for (uint32_t l = 0; l < count; ++l) {
		for (const uint32_t p : cfg.preds[loops[l].header]) {
			if (cfg.reachable(p) && !contains(l, p)) {
				loops[l].outsidePreds.push_back(p);
			}
		}
	}
}

void layoutBlocks(MutableFunction& fn) {
	const Cfg cfg(fn);
	const auto n = cfg.size();
	std::vector<std::vector<uint32_t>> loopOf(n); // of a header: the blocks of its loop in reverse post-order
	for (auto& loop : LoopNest(cfg).loops) {
		auto& body = loopOf[loop.header];
		body = std::move(loop.body);
		std::sort(body.begin(), body.end(),
		          [&](uint32_t a, uint32_t b) { return cfg.rpoNumber[a] < cfg.rpoNumber[b]; });
	}
	std::vector<uint32_t> order;
	std::vector<char> placed(n, 0);
	// the blocks still to place, one list per loop that is being placed
	std::vector<std::pair<const std::vector<uint32_t>*, size_t>> stack {{&cfg.rpo, 0}};
	while (!stack.empty()) {
		auto& [blocks, next] = stack.back();
		if (next == blocks->size()) {
			stack.pop_back();
			continue;
		}
		const uint32_t b = (*blocks)[next++];
		if (!placed[b]) {
			placed[b] = 1;
			order.push_back(b);
			if (!loopOf[b].empty()) {
				stack.emplace_back(&loopOf[b], 0);
			}
		}
	}
	for (uint32_t b = 0; b < n; ++b) {
		if (!placed[b]) {
			order.push_back(b);
		}
	}
	std::vector<MBlock> blocks;
	blocks.reserve(n);
	for (const uint32_t b : order) {
		blocks.push_back(std::move(fn.blocks[b]));
	}
	fn.blocks = std::move(blocks);
}

Preheaders::Preheaders(MutableFunction& fn, const LoopNest& nest)
    : fn_(fn), nest_(nest), block_(nest.loops.size(), NONE), firstNew_(static_cast<uint32_t>(fn.blocks.size())) {
}

bool Preheaders::possible(uint32_t loop) const {
	const auto& l = nest_.loops[loop];
	return l.header != 0 && !l.outsidePreds.empty() &&
	       std::all_of(l.outsidePreds.begin(), l.outsidePreds.end(), [&](uint32_t p) { return p < l.header; });
}

uint32_t Preheaders::of(uint32_t loop) {
	auto& result = block_[loop];
	if (result != NONE) {
		return result;
	}
	const auto& l = nest_.loops[loop];
	if (l.outsidePreds.size() == 1 &&
	    fn_.blocks[l.outsidePreds[0]].terminator().inst.op == static_cast<uint16_t>(Op::Br)) {
		return result = l.outsidePreds[0];
	}
	const auto& header = fn_.blocks[l.header];
	const uint32_t headerUid = header.uid;
	MBlock q;
	q.uid = fn_.freshBlockUid();
	const uint16_t argc = header.argCount();
	MInst br;
	br.inst.op = static_cast<uint16_t>(Op::Br);
	br.inst.a = headerUid;
	br.uid = fn_.freshUid();
	br.list.push_back(argc);
	for (uint16_t j = 0; j < argc; ++j) {
		MInst arg;
		arg.inst.op = static_cast<uint16_t>(Op::BlockArg);
		arg.inst.type = header.insts[j].inst.type;
		arg.inst.a = j;
		arg.uid = fn_.freshUid();
		q.insts.push_back(arg);
		br.list.push_back(arg.uid);
	}
	q.insts.push_back(std::move(br));
	for (const uint32_t p : l.outsidePreds) {
		forEachBlock(fn_.blocks[p].terminator(), [&](uint32_t& target) {
			if (target == headerUid) {
				target = q.uid;
			}
		});
	}
	result = static_cast<uint32_t>(fn_.blocks.size());
	fn_.blocks.push_back(std::move(q));
	newLoop_.push_back(loop);
	return result;
}

void Preheaders::place() {
	if (newLoop_.empty()) {
		return;
	}
	std::vector<uint32_t> before(firstNew_, NONE); // per block, the new block that goes before it
	for (uint32_t i = 0; i < newLoop_.size(); ++i) {
		before[nest_.loops[newLoop_[i]].header] = firstNew_ + i;
	}
	std::vector<MBlock> blocks;
	blocks.reserve(fn_.blocks.size());
	for (uint32_t b = 0; b < firstNew_; ++b) {
		if (before[b] != NONE) {
			blocks.push_back(std::move(fn_.blocks[before[b]]));
		}
		blocks.push_back(std::move(fn_.blocks[b]));
	}
	fn_.blocks = std::move(blocks);
	newLoop_.clear();
}

} // namespace nautilus::passes
