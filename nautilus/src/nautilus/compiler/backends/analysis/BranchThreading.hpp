#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace nautilus::compiler {

/// Finds the edges that need not enter the block they lead to. `if (a && b) {...}` is traced as
///
///     ^b1: condbr %a, ^b2, ^b3      ^b2: %b = cmp ...; br ^b4(%b)      ^b3: br ^b4(false)
///     ^b4(%c: bool): condbr %c, ^b5, ^b6
///
/// where ^b3 can jump to ^b6, and ^b2 can branch on its compare. Nothing is left that enters ^b4, and no bool has to
/// be put in a register to be tested there.
///
/// The module is not changed: the lowerings follow the edges when they emit a branch (`follow`), and skip the blocks
/// that nothing enters any more. The parameters of a block that an edge passes may be read behind it, so the edge
/// writes those all the same. (That is no SSA form, but the registers of the lowerings need none.)
class BranchThreading {
public:
	/// A list that is nearly always short: the lowerings follow every threaded edge a few times, and most of what that
	/// cost was the memory of such lists.
	template <typename T>
	class ShortList {
	public:
		void push_back(const T& value) {
			if (size_ < INLINE) {
				inline_[size_] = value;
			} else {
				if (size_ == INLINE) {
					more_.assign(inline_.begin(), inline_.end());
				}
				more_.push_back(value);
			}
			++size_;
		}

		template <typename Predicate>
		void eraseIf(Predicate predicate) {
			T* const end = std::remove_if(data(), data() + size_, predicate);
			const auto left = static_cast<uint32_t>(end - data());
			if (size_ > INLINE) {
				if (left <= INLINE) {
					std::copy(data(), end, inline_.begin());
				}
				more_.resize(left);
			}
			size_ = left;
		}

		void clear() {
			more_.clear();
			size_ = 0;
		}

		size_t size() const {
			return size_;
		}
		bool empty() const {
			return size_ == 0;
		}
		const T* begin() const {
			return size_ > INLINE ? more_.data() : inline_.data();
		}
		const T* end() const {
			return begin() + size_;
		}
		const T& operator[](size_t i) const {
			return begin()[i];
		}
		operator std::span<const T>() const {
			return {begin(), size_};
		}

	private:
		static constexpr uint32_t INLINE = 6;

		T* data() {
			return size_ > INLINE ? more_.data() : inline_.data();
		}

		uint32_t size_ = 0;
		std::array<T, INLINE> inline_ {}; ///< all of them, up to that many
		std::vector<T> more_;             ///< all of them, if there are more
	};

	/// A block parameter and what an edge writes to it.
	struct Binding {
		uint32_t param;
		nir::Ref value;
	};

	/// A block that is entered, with its arguments and what is written to the parameters of the blocks passed before
	/// it.
	struct Exit {
		ShortList<Binding> writes;
		uint32_t target = nir::NONE;
		ShortList<nir::Ref> args;
	};

	/// Where an edge that is followed leads to: to `onTrue`, or to one of both if the branch does a test itself.
	struct Path {
		nir::Ref condition = nir::NONE; ///< of the test, or NONE
		ShortList<Binding> writes;      ///< on both sides of the test
		Exit onTrue, onFalse;

		/// Whether the edge needs the value of the condition for anything but the test.
		bool passesCondition() const {
			const auto passes = [&](const Exit& exit) {
				return isWritten(exit.writes) ||
				       std::find(exit.args.begin(), exit.args.end(), condition) != exit.args.end();
			};
			return isWritten(writes) || passes(onTrue) || passes(onFalse);
		}

	private:
		bool isWritten(const ShortList<Binding>& list) const {
			return std::any_of(list.begin(), list.end(), [&](const Binding& b) { return b.value == condition; });
		}
	};

	void clear() {
		plans_.clear();
	}

	/// Whether the edge that leaves block `from` on `side` (0 for a `br` and the true side of a `condbr`) passes
	/// blocks.
	bool isThreaded(uint32_t from, uint32_t side) const {
		return !plans_.empty() && plans_[from * 2 + side].steps != 0;
	}

	/// Whether that edge ends in a test that the branch does itself.
	bool endsInTest(uint32_t from, uint32_t side) const {
		return isThreaded(from, side) && plans_[from * 2 + side].test;
	}

	/// Decides for all edges. `preds` is the number of edges into each block, and is brought up to date. `mayPass(b)`
	/// tells whether the lowering can do without entering block `b`, which holds nothing but its terminator;
	/// `staysWhole(b)` whether it turns the `condbr` of block `b` into conditional moves, together with the blocks
	/// behind it; `constantOf(ref)` is the value of a constant; `drop(b)` is called for each block that nothing enters
	/// any more.
	template <typename MayPass, typename StaysWhole, typename ConstantOf, typename Drop>
	void find(const nir::Module& module, std::span<const nir::Inst> insts, std::span<const nir::BlockRecord> blocks,
	          std::span<const uint32_t> useCount, std::vector<uint32_t>& preds, MayPass mayPass, StaysWhole staysWhole,
	          ConstantOf constantOf, Drop drop) {
		plans_.clear();
		module_ = &module;
		insts_ = insts;
		blocks_ = blocks;
		useCount_ = useCount;
		if (!hasTest()) {
			return; // like most functions, which pay for nothing but this look at their blocks
		}
		tests_.assign(blocks.size(), Unknown);
		kept_.assign(blocks.size(), 0);
		const auto isTest = [&](uint32_t b) {
			if (tests_[b] == Unknown) {
				tests_[b] = isTestOfParameter(b) && mayPass(b) && !staysWhole(b) ? Yes : No;
			}
			return tests_[b] == Yes;
		};
		findLeads();
		plans_.assign(blocks.size() * 2, Plan());
		findEntries();
		for (uint32_t b = 0; b < blocks.size(); ++b) {
			const uint32_t sides = sidesOf(b);
			if (sides == 0) {
				continue;
			}
			if (kept_[b] != 0) {
				continue;
			}
			const auto plan = [&](uint32_t from, uint32_t side) {
				return planOf(from, side, sidesOf(from) == 1, preds, isTest, mayPass, constantOf);
			};
			for (uint32_t side = 0; side < sides; ++side) {
				plans_[b * 2 + side] = plan(b, side);
			}
			if (sides == 1) {
				continue;
			}
			// Conditional moves choose what both sides pass on, unless that is known on both. (To find out whether a
			// branch becomes such moves costs more than a plan, so only for those where it matters.)
			std::array<uint32_t, 2> arms {nir::NONE, nir::NONE};
			bool isDecided = true, matters = false;
			for (uint32_t side = 0; side < 2; ++side) {
				const uint32_t arm = edge(b, side).first;
				Plan way = plans_[b * 2 + side];
				if (arm > b && preds[arm] == 1) {
					arms[side] = arm;
					if (way.steps == 0 && isOp(terminator(arm), nir::Op::Br)) {
						way = plan(arm, 0);
					}
				}
				isDecided = isDecided && way.steps != 0 && !way.test;
				matters = matters || way.steps != 0;
			}
			if (matters && !isDecided && staysWhole(b)) {
				plans_[b * 2] = plans_[b * 2 + 1] = Plan();
				for (const uint32_t arm : arms) {
					if (arm != nir::NONE) {
						kept_[arm] = 1;
					}
				}
			}
		}
		recount(preds, drop);
	}

	bool empty() const {
		return plans_.empty();
	}

	/// The way of an edge.
	Path follow(uint32_t from, uint32_t side) const {
		const Plan& plan = plans_[from * 2 + side];
		Path path;
		ShortList<Binding> bindings;
		if (!plan.test) {
			path.onTrue = walk(from, side, plan.steps, bindings);
			return path;
		}
		Exit before = walk(from, side, plan.steps - 1, bindings);
		const uint32_t test = before.target;
		pass(test, before.args, bindings, before.writes);
		path.writes = std::move(before.writes);
		path.condition = valueOf(terminator(test).a, bindings);
		// (the sides of the test go on like those of the block it is in, where the condition is known)
		auto trueBindings = bindings;
		path.onTrue = walk(test, 0, plans_[test * 2].steps, trueBindings);
		path.onFalse = walk(test, 1, plans_[test * 2 + 1].steps, bindings);
		if (readsWritten(path.onTrue, path.writes) || readsWritten(path.onFalse, path.writes)) {
			// a side needs what a parameter held before the edge: each side writes it together with its own copies
			addWrites(path.onTrue, path.writes);
			addWrites(path.onFalse, path.writes);
			path.writes.clear();
		}
		return path;
	}

private:
	static constexpr uint32_t MAX_STEPS = 6;
	static constexpr uint32_t MAX_TESTS = 4; ///< edges into a block whose test is repeated by each of them
	static constexpr uint32_t MAX_ARGS = 4;

	struct Plan {
		uint8_t steps = 0; ///< blocks that the edge passes
		uint8_t sides = 0; ///< a bit for each: the side on which it leaves the block
		bool test = false; ///< it stops at the last one, whose test the branch does itself
	};

	enum Answer : uint8_t { Unknown, Yes, No };

	const nir::Inst& terminator(uint32_t b) const {
		return insts_[blocks_[b].first + blocks_[b].count - 1];
	}

	static bool isOp(const nir::Inst& inst, nir::Op op) {
		return static_cast<nir::Op>(inst.op) == op;
	}

	static bool isBranch(const nir::Inst& inst) {
		return isOp(inst, nir::Op::Br) || isOp(inst, nir::Op::CondBr);
	}

	std::pair<uint32_t, std::span<const uint32_t>> edge(uint32_t from, uint32_t side) const {
		const auto& last = terminator(from);
		const uint32_t* list = module_->extra.data() + last.c;
		if (isOp(last, nir::Op::Br)) {
			return {last.a, {list + 1, list[0]}};
		}
		if (side == 0) {
			return {last.b, {list + 2, list[1]}};
		}
		return {nir::condBrList(list).falseBlock(), nir::condBrList(list).falseArgs()};
	}

	uint32_t sidesOf(uint32_t b) const {
		return isOp(terminator(b), nir::Op::CondBr) ? 2 : isOp(terminator(b), nir::Op::Br) ? 1 : 0;
	}

	static nir::Ref valueOf(nir::Ref ref, std::span<const Binding> bindings) {
		const auto bound =
		    std::find_if(bindings.begin(), bindings.end(), [&](const Binding& b) { return b.param == ref; });
		return bound != bindings.end() ? bound->value : ref;
	}

	/// Binds the parameters of a block that is passed.
	void bind(uint32_t block, std::span<const nir::Ref> values, ShortList<Binding>& bindings) const {
		for (uint32_t k = 0; k < values.size(); ++k) {
			const uint32_t param = blocks_[block].first + k;
			// (a loop may pass a block twice)
			bindings.eraseIf([&](const Binding& b) { return b.param == param; });
			bindings.push_back({param, values[k]});
		}
	}

	/// Also adds those that are read elsewhere to `writes`.
	void pass(uint32_t block, std::span<const nir::Ref> values, ShortList<Binding>& bindings,
	          ShortList<Binding>& writes) const {
		bind(block, values, bindings);
		for (uint32_t k = 0; k < values.size(); ++k) {
			const uint32_t param = blocks_[block].first + k;
			if (isReadBehind(block, param)) {
				writes.eraseIf([&](const Binding& b) { return b.param == param; });
				writes.push_back({param, values[k]});
			}
		}
	}

	/// The end of an edge after the first `steps` blocks of its plan.
	Exit walk(uint32_t from, uint32_t side, uint32_t steps, ShortList<Binding>& bindings) const {
		const uint32_t sides = plans_[from * 2 + side].sides;
		Exit exit;
		auto [target, args] = edge(from, side);
		const auto bind = [&] {
			exit.args.clear();
			for (const nir::Ref ref : args) {
				exit.args.push_back(valueOf(ref, bindings));
			}
		};
		bind();
		for (uint32_t step = 0; step < steps; ++step) {
			pass(target, exit.args, bindings, exit.writes);
			std::tie(target, args) = edge(target, (sides >> step) & 1);
			bind();
		}
		exit.target = target;
		eraseArguments(exit);
		return exit;
	}

	/// The arguments of the block that is entered replace what a block writes that was passed before, if it is the
	/// same.
	void eraseArguments(Exit& exit) const {
		const auto& block = blocks_[exit.target];
		exit.writes.eraseIf(
		    [&](const Binding& b) { return b.param >= block.first && b.param < block.first + block.argCount; });
	}

	static bool readsWritten(const Exit& exit, std::span<const Binding> writes) {
		return std::any_of(writes.begin(), writes.end(), [&](const Binding& written) {
			return std::find(exit.args.begin(), exit.args.end(), written.param) != exit.args.end() ||
			       std::any_of(exit.writes.begin(), exit.writes.end(),
			                   [&](const Binding& b) { return b.value == written.param; });
		});
	}

	void addWrites(Exit& exit, std::span<const Binding> writes) const {
		for (const Binding& write : writes) {
			if (std::none_of(exit.writes.begin(), exit.writes.end(),
			                 [&](const Binding& b) { return b.param == write.param; })) {
				exit.writes.push_back(write);
			}
		}
		eraseArguments(exit);
	}

	/// Counts the edges into each block again, from the blocks that are still entered, and drops the others.
	template <typename Drop>
	void recount(std::vector<uint32_t>& preds, Drop drop) const {
		std::fill(preds.begin(), preds.end(), 0);
		std::vector<uint32_t> open;
		std::vector<uint8_t> isEntered(blocks_.size(), 0);
		const auto enter = [&](uint32_t b) {
			if (isEntered[b] == 0) {
				isEntered[b] = 1;
				open.push_back(b);
			}
		};
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			if (b == 0 || (blocks_[b].flags & nir::BLOCK_LANDING_PAD) != 0) {
				enter(b);
			}
		}
		while (!open.empty()) {
			const uint32_t b = open.back();
			open.pop_back();
			for (uint32_t side = 0; side < sidesOf(b); ++side) {
				const auto count = [&](uint32_t to) {
					++preds[to];
					enter(to);
				};
				if (!isThreaded(b, side)) {
					count(edge(b, side).first);
					continue;
				}
				const Path path = follow(b, side);
				count(path.onTrue.target);
				if (path.condition != nir::NONE) {
					count(path.onFalse.target);
				}
			}
		}
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			if (isEntered[b] == 0) {
				drop(b);
			}
		}
	}

	bool holdsOnlyTerminator(uint32_t b) const {
		return blocks_[b].count == blocks_[b].argCount + 1u;
	}

	bool isParameterOf(uint32_t b, nir::Ref ref) const {
		return nir::isValueRef(ref) && ref >= blocks_[b].first && ref < blocks_[b].first + blocks_[b].argCount;
	}

	bool isTestOfParameter(uint32_t b) const {
		return holdsOnlyTerminator(b) && isOp(terminator(b), nir::Op::CondBr) && isParameterOf(b, terminator(b).a);
	}

	/// Whether anything but the terminator of its block reads the parameter.
	bool isReadBehind(uint32_t block, uint32_t param) const {
		uint32_t uses = 0;
		nir::forEachRef(terminator(block), module_->extra.data(), nir::Level::SSA,
		                [&](const uint32_t& ref) { uses += ref == param ? 1 : 0; });
		return useCount_[param] != uses;
	}

	bool hasTest() const {
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			if (isTestOfParameter(b)) {
				return true;
			}
		}
		return false;
	}

	/// Marks the blocks through which an edge may get to a test, so that the others cost nothing.
	void findLeads() {
		leads_.assign(blocks_.size(), 0);
		for (uint32_t b = static_cast<uint32_t>(blocks_.size()); b-- > 0;) {
			if (!holdsOnlyTerminator(b)) {
				continue;
			}
			if (isOp(terminator(b), nir::Op::Br)) {
				leads_[b] = terminator(b).a <= b ? 1 : leads_[terminator(b).a];
			} else if (isTestOfParameter(b)) {
				leads_[b] = 1;
			}
		}
	}

	/// The one edge into each block that has only one.
	void findEntries() {
		entries_.assign(blocks_.size(), nir::NONE);
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			for (uint32_t side = 0; side < sidesOf(b); ++side) {
				uint32_t& entry = entries_[edge(b, side).first];
				entry = entry == nir::NONE ? b * 2 + side : MANY;
			}
		}
	}

	/// The value of a bool on an edge: that of a constant, or the one with which a branch on it was left before.
	template <typename ConstantOf>
	std::optional<bool> knownOn(uint32_t from, uint32_t side, nir::Ref ref, ConstantOf constantOf) const {
		if (const auto constant = constantOf(ref)) {
			return (*constant & 1) != 0;
		}
		for (uint32_t step = 0; step < MAX_STEPS; ++step) {
			if (isOp(terminator(from), nir::Op::CondBr) && terminator(from).a == ref) {
				return side == 0;
			}
			const uint32_t entry = entries_[from];
			if (from == 0 || entry == nir::NONE || entry == MANY || entry / 2 >= from) {
				break;
			}
			from = entry / 2;
			side = entry % 2;
		}
		return std::nullopt;
	}

	template <typename IsTest, typename MayPass, typename ConstantOf>
	Plan planOf(uint32_t from, uint32_t side, bool mayTest, std::span<const uint32_t> preds, IsTest isTest,
	            MayPass mayPass, ConstantOf constantOf) const {
		Plan plan, best;
		auto [target, args] = edge(from, side);
		if (leads_[target] == 0) {
			return best;
		}
		ShortList<Binding> bindings;
		ShortList<nir::Ref> values;
		for (uint32_t step = 0; step < MAX_STEPS; ++step) {
			if (!holdsOnlyTerminator(target) || args.size() > MAX_ARGS || !isBranch(terminator(target))) {
				break;
			}
			values.clear();
			for (const nir::Ref ref : args) {
				values.push_back(valueOf(ref, bindings));
			}
			bind(target, values, bindings);
			uint32_t next = 0;
			if (isOp(terminator(target), nir::Op::CondBr)) {
				if (!isTest(target)) {
					break;
				}
				const uint32_t param = terminator(target).a;
				const nir::Ref value = valueOf(param, bindings);
				const auto decided = knownOn(from, side, value, constantOf);
				plan.steps = static_cast<uint8_t>(step + 1);
				if (!decided.has_value()) {
					if (mayTest && !isReadBehind(target, param) && preds[target] <= MAX_TESTS &&
					    edge(target, 0).second.size() <= MAX_ARGS && edge(target, 1).second.size() <= MAX_ARGS) {
						plan.test = true;
						best = plan;
					}
					break;
				}
				next = *decided ? 0 : 1;
				plan.sides |= static_cast<uint8_t>(next << step);
				best = plan;
			} else if (!mayPass(target)) {
				break;
			}
			std::tie(target, args) = edge(target, next);
		}
		return best;
	}

	static constexpr uint32_t MANY = nir::NONE - 1;

	const nir::Module* module_ = nullptr;
	std::span<const nir::Inst> insts_;
	std::span<const nir::BlockRecord> blocks_;
	std::span<const uint32_t> useCount_;
	std::vector<Plan> plans_;       ///< two for each block: of the `br` or the true side, and of the false side
	std::vector<uint32_t> entries_; ///< see findEntries
	std::vector<Answer> tests_;
	std::vector<uint8_t> leads_; ///< see findLeads
	std::vector<uint8_t> kept_;  ///< the sides of a branch that becomes conditional moves
};

} // namespace nautilus::compiler
