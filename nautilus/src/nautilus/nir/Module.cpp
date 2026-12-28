#include "nautilus/nir/Module.hpp"
#include "nautilus/common/Deterministic.hpp"
#include <algorithm>
#include <cstring>
#include <random>

namespace nautilus::nir {

uint32_t Module::internName(std::string_view s) {
	const bool search = searches(names.size());
	if (search) {
		for (uint32_t i = 0; i < names.size(); ++i) {
			// a module read from an image has not been verified yet
			if (uint64_t(names[i].offset) + names[i].length <= nameBytes.size() && name(i) == s) {
				return i;
			}
		}
	} else if (auto it = nameIndex_.find(std::string(s)); it != nameIndex_.end()) {
		return it->second;
	}
	auto id = static_cast<uint32_t>(names.size());
	names.push_back(NameRecord {static_cast<uint32_t>(nameBytes.size()), static_cast<uint32_t>(s.size())});
	nameBytes.insert(nameBytes.end(), s.begin(), s.end());
	if (!search) {
		nameIndex_.emplace(std::string(s), id);
	}
	return id;
}

std::string_view Module::name(uint32_t id) const {
	auto& n = names[id];
	return std::string_view(nameBytes.data() + n.offset, n.length);
}

uint32_t Module::internDebugName(std::string_view s) {
	for (uint32_t i = 0; i < debugNames.size(); ++i) {
		if (debugName(i) == s) {
			return i;
		}
	}
	auto id = static_cast<uint32_t>(debugNames.size());
	debugNames.push_back(NameRecord {static_cast<uint32_t>(debugNameBytes.size()), static_cast<uint32_t>(s.size())});
	debugNameBytes.insert(debugNameBytes.end(), s.begin(), s.end());
	return id;
}

std::string_view Module::debugName(uint32_t id) const {
	auto& n = debugNames[id];
	return std::string_view(debugNameBytes.data() + n.offset, n.length);
}

uint32_t Module::internDebugLocation(std::string_view file, uint32_t line, uint32_t column) {
	const auto fileId = internDebugName(file);
	for (uint32_t i = 0; i < debugLocations.size(); ++i) {
		const auto& l = debugLocations[i];
		if (l.file == fileId && l.line == line && l.column == column) {
			return i;
		}
	}
	debugLocations.push_back(DebugLocationRecord {fileId, line, column});
	return static_cast<uint32_t>(debugLocations.size() - 1);
}

uint32_t Module::regionOf(uint32_t function, uint32_t inst) const {
	const auto at = static_cast<size_t>(functions[function].firstInst) + inst;
	return at < debugInstRegions.size() ? debugInstRegions[at] : NONE;
}

uint32_t Module::locationOf(uint32_t function, uint32_t inst) const {
	const auto at = static_cast<size_t>(functions[function].firstInst) + inst;
	return at < debugInstLocations.size() ? debugInstLocations[at] : NONE;
}

std::string Module::locationText(uint32_t location) const {
	const auto& record = debugLocations[location];
	const auto file = debugName(record.file);
	const auto slash = file.find_last_of('/');
	return std::string(slash == std::string_view::npos ? file : file.substr(slash + 1)) + ":" +
	       std::to_string(record.line);
}

uint32_t Module::internSignature(TypeWord result, std::span<const TypeWord> params) {
	const bool search = searches(signatures.size());
	std::vector<uint32_t> key;
	if (search) {
		for (uint32_t i = 0; i < signatures.size(); ++i) {
			const auto& r = signatures[i];
			if (r.result == result && r.paramCount == params.size() &&
			    uint64_t(r.paramTypes) + r.paramCount <= extra.size() &&
			    std::equal(params.begin(), params.end(), extra.begin() + r.paramTypes)) {
				return i;
			}
		}
	} else {
		key.reserve(params.size() + 1);
		key.push_back(result);
		key.insert(key.end(), params.begin(), params.end());
		if (auto it = signatureIndex_.find(key); it != signatureIndex_.end()) {
			return it->second;
		}
	}
	auto id = static_cast<uint32_t>(signatures.size());
	uint32_t offset = 0;
	if (!params.empty()) {
		offset = static_cast<uint32_t>(extra.size());
		extra.insert(extra.end(), params.begin(), params.end());
	}
	signatures.push_back(SignatureRecord {result, static_cast<uint32_t>(params.size()), offset});
	if (!search) {
		signatureIndex_.emplace(std::move(key), id);
	}
	return id;
}

uint32_t Module::internCallee(const CalleeRecord& r) {
	const bool search = searches(callees.size());
	std::array<uint32_t, 4> key {r.kind, r.target, r.signature, r.attrs};
	if (search) {
		for (uint32_t i = 0; i < callees.size(); ++i) {
			const auto& c = callees[i];
			if (c.target == r.target && c.kind == r.kind && c.signature == r.signature && c.attrs == r.attrs) {
				return i;
			}
		}
	} else if (auto it = calleeIndex_.find(key); it != calleeIndex_.end()) {
		return it->second;
	}
	auto id = static_cast<uint32_t>(callees.size());
	callees.push_back(r);
	if (!search) {
		calleeIndex_.emplace(key, id);
	}
	return id;
}

uint32_t Module::internPointer(const PointerRecord& r) {
	const bool search = searches(pointers.size());
	std::array<uint64_t, 4> key {static_cast<uint64_t>(r.kind) | (static_cast<uint64_t>(r.mode) << 8) |
	                                 (static_cast<uint64_t>(r.provenance) << 16),
	                             r.nameId, r.address, r.reserved};
	if (search) {
		for (uint32_t i = 0; i < pointers.size(); ++i) {
			const auto& p = pointers[i];
			if (p.address == r.address && p.kind == r.kind && p.mode == r.mode && p.provenance == r.provenance &&
			    p.nameId == r.nameId && p.reserved == r.reserved) {
				return i;
			}
		}
	} else if (auto it = pointerIndex_.find(key); it != pointerIndex_.end()) {
		return it->second;
	}
	auto id = static_cast<uint32_t>(pointers.size());
	pointers.push_back(r);
	if (!search) {
		pointerIndex_.emplace(key, id);
	}
	return id;
}

uint32_t Module::addBinding(uint32_t nameId, TypeId type, uint32_t size, uint32_t align) {
	bindings.push_back(BindingRecord {nameId, static_cast<uint32_t>(type), size, align});
	return static_cast<uint32_t>(bindings.size() - 1);
}

uint32_t Module::internData(std::span<const std::byte> bytes, uint32_t align) {
	ensureIndexes();
	auto key = std::make_pair(align, std::vector<std::byte>(bytes.begin(), bytes.end()));
	auto it = dataIndex_.find(key);
	if (it != dataIndex_.end()) {
		return it->second;
	}
	// contents are aligned to `align` inside dataBytes (§4.10)
	size_t offset = (dataBytes.size() + align - 1) / align * align;
	dataBytes.resize(offset, std::byte {0});
	dataBytes.insert(dataBytes.end(), bytes.begin(), bytes.end());
	auto id = static_cast<uint32_t>(data.size());
	data.push_back(DataRecord {static_cast<uint32_t>(bytes.size()), align, static_cast<uint32_t>(offset), 0});
	dataIndex_.emplace(std::move(key), id);
	return id;
}

void Module::rebuildIndexes() {
	nameIndex_.clear();
	signatureIndex_.clear();
	calleeIndex_.clear();
	pointerIndex_.clear();
	dataIndex_.clear();
	indexesStale_ = true;
}

void Module::buildIndexes() {
	indexesStale_ = false;
	// records that point out of their byte or word sections are skipped: a module read from an image has not been
	// verified yet
	for (uint32_t i = 0; i < names.size(); ++i) {
		if (uint64_t(names[i].offset) + names[i].length <= nameBytes.size()) {
			nameIndex_.emplace(std::string(name(i)), i);
		}
	}
	for (uint32_t i = 0; i < signatures.size(); ++i) {
		auto& s = signatures[i];
		if (uint64_t(s.paramTypes) + s.paramCount > extra.size()) {
			continue;
		}
		std::vector<uint32_t> key {s.result};
		key.insert(key.end(), extra.begin() + s.paramTypes, extra.begin() + s.paramTypes + s.paramCount);
		signatureIndex_.emplace(std::move(key), i);
	}
	for (uint32_t i = 0; i < callees.size(); ++i) {
		auto& r = callees[i];
		calleeIndex_.emplace(std::array<uint32_t, 4> {r.kind, r.target, r.signature, r.attrs}, i);
	}
	for (uint32_t i = 0; i < pointers.size(); ++i) {
		auto& r = pointers[i];
		pointerIndex_.emplace(std::array<uint64_t, 4> {static_cast<uint64_t>(r.kind) |
		                                                   (static_cast<uint64_t>(r.mode) << 8) |
		                                                   (static_cast<uint64_t>(r.provenance) << 16),
		                                               r.nameId, r.address, r.reserved},
		                      i);
	}
	for (uint32_t i = 0; i < data.size(); ++i) {
		auto& d = data[i];
		if (uint64_t(d.byteOffset) + d.size > dataBytes.size()) {
			continue;
		}
		auto first = dataBytes.begin() + d.byteOffset;
		dataIndex_.emplace(std::make_pair(d.align, std::vector<std::byte>(first, first + d.size)), i);
	}
}

uint32_t Module::addImport(const ImportRecord& r) {
	imports.push_back(r);
	return static_cast<uint32_t>(imports.size() - 1);
}

uint32_t Module::addExtra(std::span<const uint32_t> words) {
	auto offset = static_cast<uint32_t>(extra.size());
	extra.insert(extra.end(), words.begin(), words.end());
	return offset;
}

Module Module::copyTables() const {
	Module m;
	m.consts = consts;
	m.signatures = signatures;
	m.callees = callees;
	m.pointers = pointers;
	m.bindings = bindings;
	m.names = names;
	m.nameBytes = nameBytes;
	m.imports = imports;
	m.data = data;
	m.dataBytes = dataBytes;
	m.functionAttrs = functionAttrs;
	m.extensions = extensions;
	m.module = module;
	m.debugLocations = debugLocations;
	m.debugInstLocations = debugInstLocations;
	m.debugRegions = debugRegions;
	m.debugInstRegions = debugInstRegions;
	m.debugNames = debugNames;
	m.debugNameBytes = debugNameBytes;
	m.debugFunctions = debugFunctions;
	m.debugParamNames = debugParamNames;
	return m;
}

Module Module::takeTables() {
	Module m = std::move(*this);
	insts = std::move(m.insts);
	extra = std::move(m.extra);
	blocks = std::move(m.blocks);
	functions = std::move(m.functions);
	allocas = std::move(m.allocas);
	m.insts.clear();
	m.extra.clear();
	m.blocks.clear();
	m.functions.clear();
	m.allocas.clear();
	m.rebuildIndexes();
	return m;
}

bool Module::copyIndexes(const Module& from) {
	if (from.indexesStale_) {
		rebuildIndexes(); // the tables are equal, so are the indexes built from them
		return true;
	}
	if (from.nameIndex_.size() != from.names.size() || from.signatureIndex_.size() != from.signatures.size() ||
	    from.calleeIndex_.size() != from.callees.size() || from.pointerIndex_.size() != from.pointers.size() ||
	    from.dataIndex_.size() != from.data.size()) {
		return false;
	}
	nameIndex_ = from.nameIndex_;
	signatureIndex_ = from.signatureIndex_;
	calleeIndex_ = from.calleeIndex_;
	pointerIndex_ = from.pointerIndex_;
	dataIndex_ = from.dataIndex_;
	indexesStale_ = false;
	return true;
}

std::span<const Inst> Module::functionInsts(uint32_t f) const {
	auto& fn = functions[f];
	return std::span<const Inst>(insts).subspan(fn.firstInst, fn.instCount);
}

std::span<Inst> Module::functionInsts(uint32_t f) {
	auto& fn = functions[f];
	return std::span<Inst>(insts).subspan(fn.firstInst, fn.instCount);
}

std::span<const BlockRecord> Module::functionBlocks(uint32_t f) const {
	auto& fn = functions[f];
	return std::span<const BlockRecord>(blocks).subspan(fn.firstBlock, fn.blockCount);
}

std::span<const AllocaRecord> Module::functionAllocas(uint32_t f) const {
	auto& fn = functions[f];
	return std::span<const AllocaRecord>(allocas).subspan(fn.firstAlloca, fn.allocaCount);
}

uint64_t currentProcessToken() {
	static const uint64_t token = [] {
		if (common::deterministicMode()) {
			return uint64_t {0x6e61757469'6c7573}; // "nautilus": measurement only (common/Deterministic.hpp)
		}
		std::random_device rd;
		uint64_t t = (static_cast<uint64_t>(rd()) << 32) | rd();
		return t == 0 ? 1 : t;
	}();
	return token;
}

} // namespace nautilus::nir
