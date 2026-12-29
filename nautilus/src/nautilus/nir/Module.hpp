#pragma once

#include "nautilus/nir/ConstPool.hpp"
#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Records.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nautilus::nir {

/// The allocator of the bytes of the data objects. Compiled code gets the address of an object in them, and an object
/// may ask for any alignment up to 4096 (§4.10): its offset is a multiple of that, so the bytes start at a page.
template <class T>
struct PageAlignedAllocator {
	using value_type = T;
	static constexpr std::align_val_t alignment {4096};

	PageAlignedAllocator() = default;
	template <class U>
	PageAlignedAllocator(const PageAlignedAllocator<U>&) noexcept {
	}
	T* allocate(size_t n) {
		return static_cast<T*>(::operator new(n * sizeof(T), alignment));
	}
	void deallocate(T* p, size_t) noexcept {
		::operator delete(p, alignment);
	}
	template <class U>
	bool operator==(const PageAlignedAllocator<U>&) const noexcept {
		return true;
	}
};

/// A module: the unit of compilation, loading, caching and serialization (13-nir-spec.md §4).
/// The sections are flat arrays that the image maps one to one; the interning tables are derived and not part of it.
class Module {
public:
	// canonical sections (§4.1)
	std::vector<Inst> insts;
	std::vector<uint32_t> extra;
	ConstPool consts;
	std::vector<BlockRecord> blocks;
	std::vector<FunctionRecord> functions;
	std::vector<SignatureRecord> signatures;
	std::vector<CalleeRecord> callees;
	std::vector<AllocaRecord> allocas;
	std::vector<PointerRecord> pointers;
	std::vector<BindingRecord> bindings;
	std::vector<NameRecord> names;
	std::vector<char> nameBytes;
	std::vector<ImportRecord> imports;
	std::vector<DataRecord> data;
	std::vector<std::byte, PageAlignedAllocator<std::byte>> dataBytes;
	std::vector<FunctionAttrRecord> functionAttrs;
	std::vector<ExtensionRecord> extensions;
	ModuleRecord module {NONE, 0, 0};

	// optional debug sections (§4.9)
	std::vector<DebugLocationRecord> debugLocations;
	std::vector<uint32_t> debugInstLocations;
	std::vector<RegionRecord> debugRegions;
	std::vector<uint32_t> debugInstRegions;
	std::vector<NameRecord> debugNames;
	std::vector<char> debugNameBytes;
	std::vector<DebugFunctionRecord> debugFunctions;
	std::vector<uint32_t> debugParamNames;

	/// Names are interned: equal strings are one id.
	uint32_t internName(std::string_view s);
	std::string_view name(uint32_t id) const;

	/// Debug names (file names, region names, parameter names) live in their own table, `debugNames`, so that debug
	/// data never adds to the canonical `names` (§4.9). Equal strings are one id; the lookup is linear because a module
	/// has a handful of regions and files.
	uint32_t internDebugName(std::string_view s);
	std::string_view debugName(uint32_t id) const;
	/// The index of a source location in `debugLocations`; equal locations are one entry.
	uint32_t internDebugLocation(std::string_view file, uint32_t line, uint32_t column);

	/// The `debugRegions` index of the region that `function` runs in at instruction `inst` (a function-relative id),
	/// or NONE. The sections are parallel to `insts`: `debugInstRegions[functions[f].firstInst + inst]`.
	[[nodiscard]] uint32_t regionOf(uint32_t function, uint32_t inst) const;
	/// The `debugLocations` index of the source location of instruction `inst` of `function`, or NONE.
	[[nodiscard]] uint32_t locationOf(uint32_t function, uint32_t inst) const;
	/// The spelling of a source location in the comments of a dump: `file.cpp:12`, without the directory.
	[[nodiscard]] std::string locationText(uint32_t location) const;
	[[nodiscard]] bool hasDebugData() const {
		return !debugInstRegions.empty() || !debugInstLocations.empty() || !debugFunctions.empty() ||
		       !debugRegions.empty();
	}

	/// Signatures are interned: equal result and type words are one signature (§4.5).
	uint32_t internSignature(TypeWord result, std::span<const TypeWord> params);
	TypeWord paramType(const SignatureRecord& sig, uint32_t i) const {
		return extra[sig.paramTypes + i];
	}

	/// Callees and pointers are interned: equal records are one entry (§4.6, §4.7).
	uint32_t internCallee(const CalleeRecord& r);
	uint32_t internPointer(const PointerRecord& r);

	/// Bindings are never interned (§4.8).
	uint32_t addBinding(uint32_t nameId, TypeId type, uint32_t size, uint32_t align);
	/// Data objects may share an address, so equal ones are one object (§4.10).
	uint32_t internData(std::span<const std::byte> bytes, uint32_t align);
	uint32_t addImport(const ImportRecord& r);

	/// Appends a list to `extra` and returns its word offset.
	uint32_t addExtra(std::span<const uint32_t> words);

	/// Recomputes the interning tables from the sections, for modules assembled by writing the arrays directly (the
	/// parser, the image loader). Of equal records the first one wins. The work waits for the next `intern…`: most
	/// modules are finished when they get here and never intern again.
	void rebuildIndexes();

	/// A copy of the module's tables without the sections of function bodies (`insts`, `extra`, `blocks`, `functions`,
	/// `allocas`) and without the interning tables (call `rebuildIndexes` once the sections are final). The conversion
	/// starts its result from it: the bodies are written anew, and copying them only to clear them is wasted work.
	/// Every section that is not a body is copied: a new section belongs in this function (the module-tables test
	/// compares it with a full copy).
	Module copyTables() const;
	/// The same tables, moved out of this module, which keeps nothing but the function bodies.
	Module takeTables();

	/// Takes the interning tables of `from`, whose tables this module has a copy of (`copyTables`), instead of making
	/// them again entry by entry. False, and nothing is taken, if `from` does not have one entry in them per record:
	/// its tables were written without interning (a module read from an image, duplicates), and `rebuildIndexes` is
	/// what to call.
	bool copyIndexes(const Module& from);

	/// Instructions, blocks and allocas of function `f`.
	std::span<const Inst> functionInsts(uint32_t f) const;
	std::span<Inst> functionInsts(uint32_t f);
	std::span<const BlockRecord> functionBlocks(uint32_t f) const;
	std::span<const AllocaRecord> functionAllocas(uint32_t f) const;

private:
	/// Whether a table of `size` records is searched instead of its index. A module of a few names, signatures and
	/// callees never makes an index, whose nodes would cost more than everything else these tables do.
	bool searches(size_t size) {
		if (!indexesStale_) {
			return false;
		}
		if (size <= MAX_SEARCHED) {
			return true;
		}
		buildIndexes();
		return false;
	}
	static constexpr size_t MAX_SEARCHED = 8;
	void ensureIndexes() {
		if (indexesStale_) [[unlikely]] {
			buildIndexes();
		}
	}
	void buildIndexes();
	/// The interning tables are empty and have to be made from the sections before they are used.
	bool indexesStale_ = true;
	std::unordered_map<std::string, uint32_t> nameIndex_;
	std::map<std::vector<uint32_t>, uint32_t> signatureIndex_;
	std::map<std::array<uint32_t, 4>, uint32_t> calleeIndex_;
	std::map<std::array<uint64_t, 4>, uint32_t> pointerIndex_;
	std::map<std::pair<uint32_t, std::vector<std::byte>>, uint32_t> dataIndex_;
};

/// The 64-bit token of this process, drawn at random once and never 0 (13-nir-spec.md §4.4).
uint64_t currentProcessToken();

} // namespace nautilus::nir
