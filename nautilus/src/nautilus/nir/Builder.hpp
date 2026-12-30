#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Operands.hpp"
#include <cassert>
#include <span>
#include <vector>

namespace nautilus::nir {

/// Appends functions to a module: mints dense instruction and block ids and maintains the use count of every value.
/// One function is open at a time; instructions go to the current block.
///
/// SSA functions keep their blocks as contiguous instruction ranges. Pre-SSA functions keep instructions in recording
/// order and list each block's instruction ids in `extra` (§4.3), written when the block is closed.
class Builder {
public:
	explicit Builder(Module& m) : m_(m) {
	}

	/// Opens a function and returns its index.
	uint32_t beginFunction(uint32_t nameId, uint32_t signature, Visibility visibility, Level level, uint32_t attrs = 0);
	/// Adds a static stack slot to the open function and returns its function-local index.
	uint32_t addAlloca(uint32_t size, uint32_t align);
	/// Opens a block and returns its function-local id. Closes the previous one. `loop` are the attributes of the loop
	/// that the block is the header of (13 §4.3.1).
	uint32_t beginBlock(uint16_t argCount = 0, uint16_t flags = 0, uint32_t loop = 0);
	/// Appends an instruction to the current block and returns its function-local id, which is also its value
	/// reference. Instructions without a result have ids too.
	Ref emit(Op op, TypeId type, uint8_t flags, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0);
	Ref emit(const Inst& inst) {
		// the case of a producer that writes a finished function: nothing to do but to append and to count
		if (blockOpen_ && !trackUses_ && level() == Level::SSA) [[likely]] {
			if (const auto id = instCount(); id <= MAX_VALUE_ID) [[likely]] {
				m_.insts.push_back(inst);
				m_.blocks.back().count++;
				return id;
			}
		}
		return emitTracked(inst);
	}
	/// Closes the open function.
	void endFunction();
	/// Appends a whole pre-SSA block: the instructions in order and the block's id list (the ids are consecutive).
	/// Equivalent to `beginBlock` and one `emit` each, without the per-instruction bookkeeping. Returns the id of the
	/// first instruction. No block may be open, and use counts are not kept.
	Ref appendPreSSABlock(std::span<const Inst> insts, uint32_t loop = 0);
	/// The same for all blocks of the open function, for a producer that knows how large they are at most: the
	/// instructions, the lists in `extra` and the block records are written in place. The room is made once, so
	/// nothing else may be added to the module's `insts` and `extra` until `finish`, which gives back what was not
	/// used. A producer that gives up before that restores the tables itself.
	class PreSSAWriter {
	public:
		/// Room for @p insts instructions and @p extraWords words of operand lists and block lists.
		PreSSAWriter(Builder& b, size_t insts, size_t extraWords);
		[[nodiscard]] Ref nextInst() const {
			return nextInst_;
		}
		void emit(const Inst& inst) {
			assert(nextInst_ < instLimit_);
			insts_[nextInst_++] = inst;
		}
		/// Adds a list to `extra`; its index.
		template <size_t N>
		uint32_t addExtra(const uint32_t (&words)[N]) {
			assert(nextExtra_ + N <= extraLimit_);
			const auto index = static_cast<uint32_t>(nextExtra_);
			for (const auto word : words) {
				extra_[nextExtra_++] = word;
			}
			return index;
		}
		/// The instructions since the last block are one, with these loop attributes (13 §4.3.1).
		void endBlock(uint32_t loop = 0);
		void finish();

	private:
		Builder& b_;
		Inst* insts_;     ///< the first instruction of the function
		uint32_t* extra_; ///< the module's `extra`
		size_t instLimit_, extraLimit_;
		Ref nextInst_ = 0, blockStart_ = 0;
		size_t nextExtra_;
	};

	/// Whether `emit` counts the uses of the values (`useCount`); on by default. A producer that never asks switches
	/// it off and saves a walk over the operands of every instruction.
	void setTrackUses(bool on) {
		trackUses_ = on;
	}
	/// Makes room for @p insts more instructions and @p extraWords more words of the extra array.
	void reserve(size_t insts, size_t extraWords);

	/// Number of uses of value `id` of the open function; constants have none.
	uint32_t useCount(Ref id) const {
		return useCount_[id];
	}
	std::span<const uint32_t> useCounts() const {
		return useCount_;
	}
	uint32_t instCount() const {
		return static_cast<uint32_t>(m_.insts.size()) - fn().firstInst;
	}
	Level level() const {
		return static_cast<Level>(fn().level);
	}

private:
	FunctionRecord& fn() {
		return m_.functions[fn_];
	}
	const FunctionRecord& fn() const {
		return m_.functions[fn_];
	}
	void closeBlock();
	Ref emitTracked(const Inst& inst);

	Module& m_;
	uint32_t fn_ = NONE;
	bool blockOpen_ = false;
	bool trackUses_ = true;
	std::vector<uint32_t> useCount_;
	std::vector<uint32_t> blockIds_; // pre-SSA: ids of the current block's instructions
};

} // namespace nautilus::nir
