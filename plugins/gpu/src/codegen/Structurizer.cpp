#include "codegen/Structurizer.hpp"
#include <algorithm>
#include <functional>

namespace nautilus::gpu::codegen {

using nir::NONE;
using nir::Op;
using passes::Cfg;
using passes::MutableFunction;

namespace {

/// The dominator-tree construction of N. Ramsey, "Beyond Relooper" (ICFP 2022): a block that several edges enter
/// follows a scope around its immediate dominator, every other block is placed where the one edge to it is. One change:
/// a block outside the loop that dominates it is placed behind the loop, not inside it, so that code after a loop is
/// written after the loop.
class Structurizer {
public:
	Structurizer(const MutableFunction& fn, const Cfg& cfg) : fn_(fn), cfg_(cfg), index_(fn.blockIndex()) {
	}

	bool build(std::vector<Statement>& out) {
		if (!reducible()) {
			return false;
		}
		loops_ = passes::findLoops(cfg_);
		loopOf_.assign(cfg_.size(), NONE);
		// innermost loops come first
		for (uint32_t l = 0; l < loops_.size(); ++l) {
			for (auto b : loops_[l].body) {
				if (loopOf_[b] == NONE) {
					loopOf_[b] = l;
				}
			}
		}
		placeFollowers();
		tree(cfg_.rpo.front(), out);
		return true;
	}

private:
	/// Reducible: every edge that goes back in reverse post-order enters a block that dominates its source.
	bool reducible() const {
		for (auto b : cfg_.rpo) {
			for (auto s : cfg_.succs[b]) {
				if (cfg_.rpoNumber[s] <= cfg_.rpoNumber[b] && !cfg_.dominates(s, b)) {
					return false;
				}
			}
		}
		return true;
	}

	bool isLoopHeader(uint32_t b) const {
		return loopOf_[b] != NONE && loops_[loopOf_[b]].header == b;
	}
	/// The outermost loop that contains `a` but not `b`, or NONE.
	uint32_t outermostLoopLeft(uint32_t a, uint32_t b) const {
		uint32_t found = NONE;
		for (uint32_t l = 0; l < loops_.size(); ++l) {
			if (loops_[l].inBody[a] && !loops_[l].inBody[b]) {
				found = l; // a loop that contains another one comes after it
			}
		}
		return found;
	}
	/// Whether every path from `b` returns without leaving the blocks `b` dominates.
	bool closed(uint32_t b) const {
		for (auto x : cfg_.rpo) {
			if (!cfg_.dominates(b, x)) {
				continue;
			}
			for (auto s : cfg_.succs[x]) {
				if (!cfg_.dominates(b, s)) {
					return false;
				}
			}
		}
		return true;
	}

	/// Decides which blocks follow a scope (or a loop) instead of being written at the edge that enters them.
	void placeFollowers() {
		inside_.resize(cfg_.size());
		behind_.resize(cfg_.size());
		std::vector<std::vector<uint32_t>> exits(loops_.size());
		for (auto b : cfg_.rpo) {
			if (b == cfg_.rpo.front()) {
				continue;
			}
			uint32_t forward = 0;
			for (auto p : cfg_.preds[b]) {
				// two edges of one `condbr` are two entries
				if (cfg_.reachable(p) && cfg_.rpoNumber[p] < cfg_.rpoNumber[b]) {
					forward += static_cast<uint32_t>(std::count(cfg_.succs[p].begin(), cfg_.succs[p].end(), b));
				}
			}
			forward = std::min<uint32_t>(forward, 2);
			const auto dominator = cfg_.idom[b];
			const auto loop = outermostLoopLeft(dominator, b);
			if (loop == NONE) {
				if (forward > 1) {
					inside_[dominator].push_back(b);
				}
			} else if (forward > 1 || !closed(b)) {
				behind_[loops_[loop].header].push_back(b);
			} else {
				exits[loop].push_back(b);
			}
		}
		// A loop can have several exits that end the function. The one that the loop condition takes (its source is the
		// header, or else the last in layout order) goes behind the loop, an early return stays at its edge.
		for (uint32_t l = 0; l < loops_.size(); ++l) {
			const auto header = loops_[l].header;
			if (exits[l].empty() || !behind_[header].empty()) {
				continue;
			}
			auto fromHeader = std::find_if(exits[l].begin(), exits[l].end(),
			                               [&](uint32_t b) { return cfg_.preds[b].front() == header; });
			behind_[header].push_back(fromHeader != exits[l].end() ? *fromHeader : exits[l].back());
		}
		follows_.assign(cfg_.size(), 0);
		for (auto* lists : {&inside_, &behind_}) {
			for (auto& list : *lists) {
				std::sort(list.begin(), list.end(),
				          [&](uint32_t a, uint32_t b) { return cfg_.rpoNumber[a] < cfg_.rpoNumber[b]; });
				for (auto b : list) {
					follows_[b] = 1;
				}
			}
		}
	}

	/// `b` and everything it dominates.
	void tree(uint32_t b, std::vector<Statement>& out) {
		if (!isLoopHeader(b)) {
			nest(b, inside_[b], inside_[b].size(), out, [&](auto& o) { code(b, o); });
			return;
		}
		nest(b, behind_[b], behind_[b].size(), out, [&](auto& o) {
			Statement loop;
			loop.kind = Statement::Kind::Loop;
			loop.block = b;
			nest(b, inside_[b], inside_[b].size(), loop.body, [&](auto& inner) { code(b, inner); });
			o.push_back(std::move(loop));
		});
	}

	/// The first `count` followers around `innermost`: the last one is behind the outermost scope.
	void nest(uint32_t b, const std::vector<uint32_t>& followers, size_t count, std::vector<Statement>& out,
	          const std::function<void(std::vector<Statement>&)>& innermost) {
		if (count == 0) {
			innermost(out);
			return;
		}
		Statement scope;
		scope.kind = Statement::Kind::Scope;
		scope.block = followers[count - 1];
		nest(b, followers, count - 1, scope.body, innermost);
		out.push_back(std::move(scope));
		tree(followers[count - 1], out);
	}

	static Statement leaf(Statement::Kind kind, uint32_t block) {
		Statement s;
		s.kind = kind;
		s.block = block;
		return s;
	}

	void code(uint32_t b, std::vector<Statement>& out) {
		out.push_back(leaf(Statement::Kind::Code, b));
		const auto& t = fn_.blocks[b].terminator();
		switch (static_cast<Op>(t.inst.op)) {
		case Op::Br:
			edge(b, index_[t.inst.a], false, out);
			break;
		case Op::CondBr: {
			Statement s;
			s.kind = Statement::Kind::If;
			s.block = b;
			edge(b, index_[t.inst.b], false, s.body);
			edge(b, index_[t.list[2 + t.list[1]]], true, s.otherwise);
			out.push_back(std::move(s));
			break;
		}
		default:
			out.push_back(leaf(Statement::Kind::Return, b));
			break;
		}
	}

	void edge(uint32_t from, uint32_t to, bool falseEdge, std::vector<Statement>& out) {
		const bool back = cfg_.rpoNumber[to] <= cfg_.rpoNumber[from];
		out.push_back(leaf(Statement::Kind::Jump, to));
		out.back().from = from;
		out.back().falseEdge = falseEdge;
		if (!back && !follows_[to]) {
			tree(to, out); // the one edge to it: the jump only passes the arguments
		}
	}

	const MutableFunction& fn_;
	const Cfg& cfg_;
	std::vector<uint32_t> index_;
	std::vector<passes::Loop> loops_;
	std::vector<uint32_t> loopOf_;
	/// Per block: the followers of its scopes in reverse post-order, and for a loop header those behind the loop.
	std::vector<std::vector<uint32_t>> inside_, behind_;
	std::vector<char> follows_;
};

/// Decides how every jump is written.
class JumpResolver {
public:
	void run(std::vector<Statement>& root) {
		mark(root, NONE);
		stack_.clear();
		write(root, NONE);
	}

private:
	struct Frame {
		Statement* statement;
		/// The block that is reached by leaving the construct at its end or with `break`: a jump target, or NONE.
		uint32_t after;
	};

	/// What `list[i]` is followed by.
	static uint32_t followOf(const std::vector<Statement>& list, size_t i, uint32_t follow) {
		if (list[i].kind == Statement::Kind::Scope) {
			return list[i].block; // the code of the block it names comes next
		}
		if (i + 1 == list.size()) {
			return follow;
		}
		// the jump that passes the arguments of the block written right behind it
		return list[i].kind == Statement::Kind::Jump ? list[i].block : NONE;
	}

	/// The construct a jump to `target` ends: the innermost one behind which `target` follows, or the loop it repeats.
	size_t leaves(uint32_t target) const {
		for (size_t i = stack_.size(); i-- > 0;) {
			const auto& f = stack_[i];
			if (f.after == target || (f.statement->kind == Statement::Kind::Loop && f.statement->block == target)) {
				return i;
			}
		}
		return stack_.size();
	}

	template <class F>
	void children(std::vector<Statement>& list, uint32_t follow, F&& visit) {
		for (size_t i = 0; i < list.size(); ++i) {
			auto& s = list[i];
			const auto next = followOf(list, i, follow);
			visit(s, next);
		}
	}

	/// First pass: which scopes a jump has to `break` out of.
	void mark(std::vector<Statement>& list, uint32_t follow) {
		children(list, follow, [&](Statement& s, uint32_t next) {
			switch (s.kind) {
			case Statement::Kind::If:
				mark(s.body, next);
				mark(s.otherwise, next);
				break;
			case Statement::Kind::Loop:
			case Statement::Kind::Scope:
				stack_.push_back({&s, next});
				// the end of a loop's body is its header again
				mark(s.body, s.kind == Statement::Kind::Loop ? s.block : next);
				stack_.pop_back();
				break;
			case Statement::Kind::Jump:
				if (s.block != next) {
					stack_[leaves(s.block)].statement->breakable = true;
				}
				break;
			default:
				break;
			}
		});
	}

	bool isTarget(const Frame& f) const {
		return f.statement->kind == Statement::Kind::Loop || f.statement->breakable;
	}

	/// How to go to `target` from inside the constructs of the stack.
	Statement::Exit exitTo(uint32_t target) {
		const auto goal = leaves(target);
		size_t innermost = stack_.size();
		while (innermost-- > 0 && !isTarget(stack_[innermost])) {
		}
		if (innermost != goal) {
			// the constructs in between pass it on when `break` has ended them
			auto& resumes = stack_[innermost].statement->resumes;
			if (std::none_of(resumes.begin(), resumes.end(), [&](const auto& r) { return r.target == target; })) {
				resumes.push_back({target, Statement::Exit::Far});
			}
			return Statement::Exit::Far;
		}
		const bool repeats =
		    stack_[goal].statement->kind == Statement::Kind::Loop && stack_[goal].statement->block == target;
		return repeats ? Statement::Exit::Continue : Statement::Exit::Break;
	}

	/// Second pass: what each jump writes, and what the constructs that far jumps pass check at their end.
	void write(std::vector<Statement>& list, uint32_t follow) {
		children(list, follow, [&](Statement& s, uint32_t next) {
			switch (s.kind) {
			case Statement::Kind::If:
				write(s.body, next);
				write(s.otherwise, next);
				break;
			case Statement::Kind::Loop:
			case Statement::Kind::Scope:
				stack_.push_back({&s, next});
				write(s.body, s.kind == Statement::Kind::Loop ? s.block : next);
				stack_.pop_back();
				for (auto& r : s.resumes) {
					r.exit = r.target == next ? Statement::Exit::FallThrough : exitTo(r.target);
				}
				break;
			case Statement::Kind::Jump:
				s.exit = s.block == next ? Statement::Exit::FallThrough : exitTo(s.block);
				break;
			default:
				break;
			}
		});
	}

	std::vector<Frame> stack_;
};

} // namespace

std::unique_ptr<std::vector<Statement>> structurize(const MutableFunction& fn, const Cfg& cfg) {
	auto root = std::make_unique<std::vector<Statement>>();
	if (!Structurizer(fn, cfg).build(*root)) {
		return nullptr;
	}
	JumpResolver().run(*root);
	return root;
}

} // namespace nautilus::gpu::codegen
