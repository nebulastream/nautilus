#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace nautilus::compiler::asmjit {

/// `select(c, s + x, s)` is `s + select(c, x, -0.0)`, and `select(c, s + x, s + y)` is `s + select(c, x, y)`; also for
/// `-` and `*`. If a loop carries `s`, only the operation then waits for the previous iteration, and not the choice.
struct FactoredSelect {
	nir::Op op;
	uint32_t common;
	uint32_t x,
	    y; ///< what is chosen if the condition holds, and if not; NONE for what `op` leaves `common` as it is with

	/// What the two sides of `select` have in common, if anything.
	template <typename IsConstant>
	static std::optional<FactoredSelect> of(std::span<const nir::Inst> insts, const nir::Inst& select,
	                                        IsConstant&& isConstant) {
		using N = nir::Op;
		const auto opOf = [&](uint32_t r) {
			return nir::isValueRef(r) ? static_cast<N>(insts[r].op) : N::BlockArg;
		};
		const auto isFactor = [](N op) {
			return op == N::Add || op == N::Sub || op == N::Mul;
		};
		// the other operand of `r`, an operation on `common`
		const auto otherOf = [&](uint32_t r, uint32_t common) -> uint32_t {
			const auto& inst = insts[r];
			return inst.a == common ? inst.b : inst.b == common && opOf(r) != N::Sub ? inst.a : nir::NONE;
		};
		const uint32_t b = select.b, c = select.c;
		if (b == c) {
			return std::nullopt;
		}
		if (const N op = opOf(b); isFactor(op) && !isConstant(c)) {
			if (const uint32_t x = otherOf(b, c); x != nir::NONE) {
				return FactoredSelect {op, c, x, nir::NONE};
			}
			if (opOf(c) == op) {
				for (const uint32_t common : {insts[b].a, insts[b].b}) {
					const uint32_t x = otherOf(b, common), y = otherOf(c, common);
					if (x != nir::NONE && y != nir::NONE && !isConstant(common)) {
						return FactoredSelect {op, common, x, y};
					}
				}
			}
		}
		if (const N op = opOf(c); isFactor(op) && !isConstant(b)) {
			if (const uint32_t y = otherOf(c, b); y != nir::NONE) {
				return FactoredSelect {op, b, nir::NONE, y};
			}
		}
		return std::nullopt;
	}
};

/// Tells whether a loop carries the result of a select to the select itself. The loops and the edges are collected when
/// they are first asked for: few functions choose between floats.
class CarriedSelects {
public:
	CarriedSelects(const nir::Module& module, std::span<const nir::Inst> insts,
	               std::span<const nir::BlockRecord> blocks, const std::vector<uint32_t>& blockOf)
	    : module_(module), insts_(insts), blocks_(blocks), blockOf_(blockOf) {
	}

	/// Whether one of `values` depends on the result that `id` had in the previous iteration of the innermost loop
	/// around it; with `computed`, only if something else than a choice was computed with it on the way.
	bool isCarried(uint32_t id, std::initializer_list<uint32_t> values, bool computed) {
		if (loopEnd_.empty()) {
			collectEdges();
		}
		uint32_t header = blockOf_[id];
		while (header != 0 && loopEnd_[header] < blockOf_[id]) {
			--header;
		}
		if (loopEnd_[header] == 0) {
			return false;
		}
		struct Step {
			uint32_t value;
			bool computed;
			bool operator==(const Step&) const = default;
		};
		constexpr uint32_t MAX_STEPS = 64; // (beyond, the select is a small part of what the iteration waits for)
		std::array<Step, MAX_STEPS> steps;
		uint32_t count = 0;
		bool found = false;
		const auto visit = [&](uint32_t r, bool through) {
			if (!nir::isValueRef(r) || blockOf_[r] < header || blockOf_[r] > loopEnd_[header]) {
				return;
			}
			if (r == id) {
				found |= through || !computed;
				return;
			}
			const Step step {r, through};
			if (count < MAX_STEPS && std::find(steps.begin(), steps.begin() + count, step) == steps.begin() + count) {
				steps[count++] = step;
			}
		};
		for (const uint32_t r : values) {
			visit(r, false);
		}
		for (uint32_t next = 0; next < count && !found; ++next) {
			const auto [value, through] = steps[next];
			const auto& inst = insts_[value];
			const auto op = static_cast<nir::Op>(inst.op);
			if (op == nir::Op::BlockArg) {
				const uint32_t block = blockOf_[value], position = value - blocks_[block].first;
				auto edge = std::lower_bound(edges_.begin(), edges_.end(), block,
				                             [](const auto& e, uint32_t b) { return e.first < b; });
				for (; edge != edges_.end() && edge->first == block; ++edge) {
					visit(edge->second[position], through);
				}
				continue;
			}
			nir::forEachRef(inst, module_.extra.data(), nir::Level::SSA,
			                [&](const uint32_t& ref) { visit(ref, through || op != nir::Op::Select); });
		}
		return found;
	}

private:
	void collectEdges() {
		loopEnd_.assign(blocks_.size(), 0);
		const auto add = [&](uint32_t from, uint32_t to, const uint32_t* args, uint32_t count) {
			if (to <= from) {
				loopEnd_[to] = std::max(loopEnd_[to], from);
			}
			if (count != 0) {
				edges_.emplace_back(to, std::span<const uint32_t>(args, count));
			}
		};
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			const auto& last = insts_[blocks_[b].first + blocks_[b].count - 1];
			const uint32_t* list = module_.extra.data() + last.c;
			if (static_cast<nir::Op>(last.op) == nir::Op::Br) {
				add(b, last.a, list + 1, list[0]);
			} else if (static_cast<nir::Op>(last.op) == nir::Op::CondBr) {
				const uint32_t argc = list[1];
				add(b, last.b, list + 2, argc);
				add(b, nir::condBrList(list).falseBlock(), list + 4 + argc, nir::condBrList(list).falseArgc());
			}
		}
		std::stable_sort(edges_.begin(), edges_.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
	}

	const nir::Module& module_;
	std::span<const nir::Inst> insts_;
	std::span<const nir::BlockRecord> blocks_;
	const std::vector<uint32_t>& blockOf_;
	std::vector<uint32_t> loopEnd_; ///< for a loop header: the last block that branches back to it, else 0
	std::vector<std::pair<uint32_t, std::span<const uint32_t>>> edges_; ///< the target and arguments, by target
};

} // namespace nautilus::compiler::asmjit
