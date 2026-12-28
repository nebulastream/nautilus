#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Operands.hpp"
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
	/// Opens a block and returns its function-local id. Closes the previous one.
	uint32_t beginBlock(uint16_t argCount = 0, uint16_t flags = 0);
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
	Ref appendPreSSABlock(std::span<const Inst> insts);
	/// The same in two steps for a producer that writes the instructions in place: `beginPreSSABlock` makes room for
	/// up to @p capacity instructions at the end of the module (default-initialized; the pointer is valid until the
	/// next instruction is added to the module), `endPreSSABlock` keeps the first @p count of them as the block.
	/// Returns the id of the first instruction.
	Inst* beginPreSSABlock(size_t capacity);
	Ref endPreSSABlock(size_t count);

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
	size_t pendingBlockStart_ = 0;
	std::vector<uint32_t> useCount_;
	std::vector<uint32_t> blockIds_; // pre-SSA: ids of the current block's instructions
};

} // namespace nautilus::nir
