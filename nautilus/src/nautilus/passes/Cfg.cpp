#include "nautilus/passes/Cfg.hpp"
#include <algorithm>

namespace nautilus::passes {

using nir::NONE;
using nir::Op;

namespace {

/// Lists of blocks, one per key, in one array: the sizes are counted first, then the lists are filled.
class BlockListsBuilder {
public:
	explicit BlockListsBuilder(uint32_t keys) : start_(keys + 2, 0) {
	}
	void count(uint32_t key) {
		++start_[key + 2];
	}
	void allocate() {
		for (size_t k = 2; k < start_.size(); ++k) {
			start_[k] += start_[k - 1];
		}
		items_.resize(start_.back());
	}
	void add(uint32_t key, uint32_t block) {
		items_[start_[key + 1]++] = block;
	}
	std::span<const uint32_t> operator[](uint32_t key) const {
		return {items_.data() + start_[key], items_.data() + start_[key + 1]};
	}

private:
	std::vector<uint32_t> start_, items_; // (counted two places late, as `BlockLists::invert`)
};

} // namespace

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
	std::vector<uint32_t> work, firstLatch;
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
		firstLatch.push_back(static_cast<uint32_t>(edges_.size()));
		edges_.insert(edges_.end(), work.begin(), work.end());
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
	// the jumps (Myers' skew-binary pointers): from a loop either to the loop around it or twice as far out as the
	// jump of that loop, so that any loop around is reached in a logarithmic number of steps. `count` stands for
	// what is around the outermost loops.
	{
		std::vector<uint32_t> depth(count + 1, 0), jump(count + 1, count);
		for (uint32_t l = count; l-- > 0;) {
			const uint32_t p = loops[l].parent == NONE ? count : loops[l].parent;
			depth[l] = depth[p] + 1;
			const uint32_t far = jump[p];
			jump[l] = depth[p] - depth[far] == depth[far] - depth[jump[far]] ? jump[far] : p;
		}
		jump_.resize(count);
		for (uint32_t l = 0; l < count; ++l) {
			jump_[l] = jump[l] == count ? NONE : jump[l];
		}
	}
	// the bodies: the blocks sorted by the number of their innermost loop, so that those of a loop and of the loops
	// in it are next to each other and no block is listed once per loop around it
	std::vector<uint32_t> begin(count + 1, 0); // by number, the first block of the loop itself
	for (uint32_t b = 0; b < n; ++b) {
		if (loopOf[b] != NONE) {
			++begin[first_[loopOf[b]] + 1];
		}
	}
	for (uint32_t k = 0; k < count; ++k) {
		begin[k + 1] += begin[k];
	}
	blocks_.resize(begin[count]);
	for (uint32_t l = 0; l < count; ++l) {
		loops[l].body = {blocks_.data() + begin[first_[l]], blocks_.data() + begin[first_[l] + size_[l]]};
	}
	for (uint32_t b = 0; b < n; ++b) {
		if (loopOf[b] != NONE) {
			blocks_[begin[first_[loopOf[b]]]++] = b;
		}
	}
	// the latches and the outside predecessors, in one array for all loops (it does not move any more once the views
	// are made)
	firstLatch.push_back(static_cast<uint32_t>(edges_.size()));
	std::vector<uint32_t> firstOutside(count + 1);
	for (uint32_t l = 0; l < count; ++l) {
		firstOutside[l] = static_cast<uint32_t>(edges_.size());
		for (const uint32_t p : cfg.preds[loops[l].header]) {
			if (cfg.reachable(p) && !contains(l, p)) {
				edges_.push_back(p);
			}
		}
	}
	firstOutside[count] = static_cast<uint32_t>(edges_.size());
	for (uint32_t l = 0; l < count; ++l) {
		loops[l].latches = {edges_.data() + firstLatch[l], edges_.data() + firstLatch[l + 1]};
		loops[l].outsidePreds = {edges_.data() + firstOutside[l], edges_.data() + firstOutside[l + 1]};
	}
}

void removeUnreachableBlocks(MutableFunction& fn) {
	const auto index = fn.blockIndex();
	std::vector<char> reachable(fn.blocks.size(), 0);
	std::vector<uint32_t> work {0};
	reachable[0] = 1;
	while (!work.empty()) {
		const uint32_t b = work.back();
		work.pop_back();
		for (const auto& mi : fn.blocks[b].insts) {
			forEachBlock(mi, [&](const uint32_t& uid) {
				if (!reachable[index[uid]]) {
					reachable[index[uid]] = 1;
					work.push_back(index[uid]);
				}
			});
		}
	}
	std::vector<MBlock> kept;
	for (size_t b = 0; b < fn.blocks.size(); ++b) {
		if (reachable[b]) {
			kept.push_back(std::move(fn.blocks[b]));
		}
	}
	fn.blocks = std::move(kept);
}

void mergeStraightLines(MutableFunction& fn) {
	const auto index = fn.blockIndex();
	std::vector<uint32_t> edges(fn.blocks.size(), 0);
	for (const auto& block : fn.blocks) {
		for (const auto& mi : block.insts) {
			forEachBlock(mi, [&](const uint32_t& uid) { ++edges[index[uid]]; });
		}
	}
	std::vector<char> merged(fn.blocks.size(), 0);
	for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
		auto& block = fn.blocks[b];
		while (!merged[b] && !block.isPad() && static_cast<nir::Op>(block.terminator().inst.op) == nir::Op::Br) {
			const uint32_t s = index[block.terminator().inst.a];
			auto& next = fn.blocks[s];
			if (s == b || s == 0 || edges[s] != 1 || next.isPad() || next.argCount() != 0) {
				break;
			}
			block.insts.pop_back();
			block.insts.insert(block.insts.end(), std::make_move_iterator(next.insts.begin()),
			                   std::make_move_iterator(next.insts.end()));
			next.insts.clear();
			merged[s] = 1;
		}
	}
	std::vector<MBlock> kept;
	for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
		if (!merged[b]) {
			kept.push_back(std::move(fn.blocks[b]));
		}
	}
	fn.blocks = std::move(kept);
}

void layoutBlocks(MutableFunction& fn) {
	const Cfg cfg(fn);
	const LoopNest nest(cfg);
	const auto n = cfg.size();
	// per loop what is placed where its header is, in reverse post-order: its own blocks and the headers of the loops
	// directly in it, which bring their loops along
	BlockListsBuilder members(static_cast<uint32_t>(nest.loops.size()));
	const auto forEachMember = [&](auto&& f) {
		for (const uint32_t b : cfg.rpo) {
			const uint32_t l = nest.loopOf[b];
			if (l == NONE) {
				continue;
			}
			f(l, b);
			if (nest.loops[l].header == b && nest.loops[l].parent != NONE) {
				f(nest.loops[l].parent, b);
			}
		}
	};
	forEachMember([&](uint32_t l, uint32_t) { members.count(l); });
	members.allocate();
	forEachMember([&](uint32_t l, uint32_t b) { members.add(l, b); });
	std::vector<uint32_t> order;
	order.reserve(fn.blocks.size());
	std::vector<char> placed(n, 0);
	// the blocks still to place, one list per loop that is being placed
	std::vector<std::pair<std::span<const uint32_t>, size_t>> stack {{std::span<const uint32_t>(cfg.rpo), 0}};
	while (!stack.empty()) {
		auto& [blocks, next] = stack.back();
		if (next == blocks.size()) {
			stack.pop_back();
			continue;
		}
		const uint32_t b = blocks[next++];
		if (!placed[b]) {
			placed[b] = 1;
			order.push_back(b);
			if (const uint32_t l = nest.loopOf[b]; l != NONE && nest.loops[l].header == b) {
				stack.emplace_back(members[l], 0);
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
