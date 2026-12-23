#include "nautilus/passes/Bundle.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>

namespace nautilus::passes {

using nir::CalleeKind;
using nir::NONE;
using nir::Op;
using nir::Ref;

namespace {

/// Copies functions of exporter modules into one destination module, remapping every table index they use.
class Bundler {
public:
	Bundler(nir::Module& dest, std::vector<MutableFunction>& functions) : m_(dest), functions_(functions) {
		for (const auto& f : functions_) {
			taken_.insert(std::string(m_.name(f.record.nameId)));
		}
		hasLocations_ = !functions_.empty() && functions_.front().hasLocations;
		hasRegions_ = !functions_.empty() && functions_.front().hasRegions;
	}

	/// The index in the destination of the copy of function `f` of `source`, made on first use.
	uint32_t copy(const BundleExporter& source, uint32_t f) {
		const auto key = std::make_pair(source.module, f);
		if (const auto it = copies_.find(key); it != copies_.end()) {
			return it->second;
		}
		const nir::Module& e = *source.module;
		const auto index = static_cast<uint32_t>(functions_.size());
		copies_.emplace(key, index);
		functions_.emplace_back(); // reserved: the body refers to its own index when it recurses
		auto fn = decode(e, f);
		fn.hasLocations = hasLocations_;
		fn.hasRegions = hasRegions_;
		for (auto& block : fn.blocks) {
			for (auto& mi : block.insts) {
				mi.location = mi.region = NONE;
				remap(source, mi);
			}
		}
		const auto moduleName = e.module.nameId == NONE ? std::string("module") : std::string(e.name(e.module.nameId));
		fn.record.nameId = m_.internName(uniqueName(moduleName + "::" + std::string(e.name(fn.record.nameId))));
		fn.record.signature = signature(e, fn.record.signature);
		fn.record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
		for (const auto& attribute : e.functionAttrs) {
			if (attribute.function == f) {
				attributes_.push_back(
				    {index, std::string(e.name(attribute.keyNameId)), std::string(e.name(attribute.valueNameId))});
			}
		}
		functions_[index] = std::move(fn);
		return index;
	}

	/// The function a name of an exporter refers to.
	static uint32_t functionNamed(const nir::Module& e, std::string_view name) {
		for (uint32_t f = 0; f < e.functions.size(); ++f) {
			if (e.name(e.functions[f].nameId) == name) {
				return f;
			}
		}
		throw BundleError("the exporter has no function '" + std::string(name) + "'");
	}

	/// The internal callee of the copy of the function that import `i` of `source` names.
	uint32_t importedCallee(const BundleExporter& source, uint32_t i) {
		const nir::Module& e = *source.module;
		if (i >= e.imports.size() || i >= source.imports.size() || source.imports[i] == nullptr ||
		    source.imports[i]->module == nullptr) {
			throw BundleError("import #" + std::to_string(i) + " has no exporter to bundle");
		}
		const auto& record = e.imports[i];
		const auto& exporter = *source.imports[i];
		const auto g = functionNamed(*exporter.module, e.name(record.functionNameId));
		const auto target = copy(exporter, g);
		nir::CalleeRecord callee {};
		callee.kind = static_cast<uint8_t>(CalleeKind::Internal);
		callee.target = target;
		// the signature and the guarantees of the copy are those of the exporter's function (invariant 8 of 13 §6.1)
		callee.signature = signature(*exporter.module, exporter.module->functions[g].signature);
		callee.attrs = exporter.module->functions[g].attrs & nir::GUARANTEE_MASK;
		return m_.internCallee(callee);
	}

	/// The entry of `m_` for the intrinsic that entry `i` of `e` names.
	uint32_t extension(const nir::Module& e, uint32_t i) {
		auto record = e.extensions[i];
		record.nameId = m_.internName(e.name(record.nameId));
		const auto known = std::find(m_.extensions.begin(), m_.extensions.end(), record);
		if (known != m_.extensions.end()) {
			return static_cast<uint32_t>(known - m_.extensions.begin());
		}
		m_.extensions.push_back(record);
		return static_cast<uint32_t>(m_.extensions.size() - 1);
	}

	struct Attribute {
		uint32_t function;
		std::string key, value;
	};
	std::vector<Attribute>& attributes() {
		return attributes_;
	}

private:
	std::string uniqueName(const std::string& candidate) {
		std::string name = candidate;
		for (int i = 2; taken_.contains(name); ++i) {
			name = candidate + "#" + std::to_string(i);
		}
		taken_.insert(name);
		return name;
	}

	uint32_t signature(const nir::Module& e, uint32_t s) {
		const auto& rec = e.signatures[s];
		std::vector<nir::TypeWord> params(e.extra.begin() + rec.paramTypes,
		                                  e.extra.begin() + rec.paramTypes + rec.paramCount);
		return m_.internSignature(rec.result, params);
	}

	uint32_t pointer(const nir::Module& e, uint32_t p) {
		if (p == NONE) {
			return NONE;
		}
		auto rec = e.pointers[p];
		if (rec.kind == static_cast<uint8_t>(nir::PointerKind::ExtensionPayload)) {
			throw BundleError("an exporter holds the address of an extension payload, which a bundle cannot copy");
		}
		if (rec.mode != static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
			rec.nameId = m_.internName(e.name(rec.nameId));
		}
		return m_.internPointer(rec);
	}

	Ref constant(const nir::Module& e, Ref r) {
		const auto& rec = e.consts.record(r);
		const auto type = static_cast<nir::TypeId>(rec.type);
		const auto provenance = static_cast<nir::Provenance>(rec.provenance);
		if (nir::isExtension(type)) {
			if (const auto* info = ext::ExtensionRegistry::instance().type(rec.type);
			    info != nullptr && info->size > 8) {
				return m_.consts.internBytes(type, provenance, e.consts.wideBytes(rec, info->size), info->align);
			}
		}
		return m_.consts.intern(type, provenance, rec.bits);
	}

	uint32_t binding(const nir::Module& e, uint32_t b) {
		const auto& rec = e.bindings[b];
		const auto name = e.name(rec.nameId);
		const auto id = m_.internName(name);
		for (uint32_t i = 0; i < m_.bindings.size(); ++i) {
			const auto& have = m_.bindings[i];
			if (have.nameId != id) {
				continue;
			}
			if (have.type != rec.type || have.size != rec.size || have.align != rec.align) {
				throw BundleError("the runtime binding '" + std::string(name) +
				                  "' has different schemas in the modules of the bundle");
			}
			return i;
		}
		return m_.addBinding(id, static_cast<nir::TypeId>(rec.type & 0xFF), rec.size, rec.align);
	}

	uint32_t callee(const BundleExporter& source, uint32_t c) {
		const nir::Module& e = *source.module;
		nir::CalleeRecord rec = e.callees[c];
		switch (static_cast<CalleeKind>(rec.kind)) {
		case CalleeKind::Internal:
			// the function is in the same exporter: copied, with the functions it reaches
			rec.signature = signature(e, rec.signature);
			{
				const uint32_t original = rec.target;
				rec.target = copy(source, original);
				// (the copy may still be under construction when the function calls itself)
				rec.attrs = e.functions[original].attrs & nir::GUARANTEE_MASK;
			}
			return m_.internCallee(rec);
		case CalleeKind::Imported:
			return importedCallee(source, rec.target);
		case CalleeKind::External:
			rec.signature = signature(e, rec.signature);
			rec.target = pointer(e, rec.target);
			return m_.internCallee(rec);
		case CalleeKind::Intrinsic:
			rec.signature = signature(e, rec.signature);
			rec.target = extension(e, rec.target);
			return m_.internCallee(rec);
		}
		throw BundleError("a callee of an unknown kind");
	}

	void remap(const BundleExporter& source, MInst& mi) {
		const nir::Module& e = *source.module;
		forEachValue(mi, [&](Ref& r) {
			if (nir::isConstRef(r)) {
				r = constant(e, r);
			}
		});
		switch (static_cast<Op>(mi.inst.op)) {
		case Op::Call:
			mi.inst.a = callee(source, mi.inst.a);
			if (uint32_t& thunk = mi.list[2 + mi.list[0]]; thunk != NONE) {
				thunk = pointer(e, thunk);
			}
			break;
		case Op::CallIndirect:
			mi.inst.b = signature(e, mi.inst.b);
			if (uint32_t& thunk = mi.list[2 + mi.list[0]]; thunk != NONE) {
				thunk = pointer(e, thunk);
			}
			break;
		case Op::FuncAddr:
			mi.inst.a = callee(source, mi.inst.a);
			break;
		case Op::DataAddr: {
			const auto& d = e.data[mi.inst.a];
			mi.inst.a = m_.internData(std::span<const std::byte>(e.dataBytes).subspan(d.byteOffset, d.size), d.align);
			break;
		}
		case Op::BindAddr:
			mi.inst.a = binding(e, mi.inst.a);
			break;
		case Op::PtrConst:
			mi.inst.a = pointer(e, mi.inst.a);
			break;
		default:
			break;
		}
	}

	nir::Module& m_;
	std::vector<MutableFunction>& functions_;
	std::set<std::string> taken_;
	std::map<std::pair<const nir::Module*, uint32_t>, uint32_t> copies_;
	std::vector<Attribute> attributes_;
	bool hasLocations_ = false;
	bool hasRegions_ = false;
};

} // namespace

nir::Module bundleImports(const nir::Module& root, std::span<const BundleExporter* const> exporters) {
	if (root.imports.empty()) {
		return root;
	}
	nir::Module out = copyForRewrite(root);
	std::vector<MutableFunction> functions;
	functions.reserve(root.functions.size());
	for (uint32_t f = 0; f < root.functions.size(); ++f) {
		functions.push_back(decode(root, f));
	}
	Bundler bundler(out, functions);
	BundleExporter rootSource;
	rootSource.module = &root;
	rootSource.imports.assign(exporters.begin(), exporters.end());
	// every imported callee of the module becomes an internal callee of the copy of the function it names; the callee
	// table keeps its numbering, so no instruction changes
	for (uint32_t c = 0; c < out.callees.size(); ++c) {
		if (out.callees[c].kind != static_cast<uint8_t>(CalleeKind::Imported)) {
			continue;
		}
		const auto rewritten = bundler.importedCallee(rootSource, out.callees[c].target);
		out.callees[c] = out.callees.at(rewritten);
	}
	for (const auto& fn : functions) {
		encode(fn, out);
	}
	out.imports.clear();
	for (const auto& a : bundler.attributes()) {
		out.functionAttrs.push_back({a.function, out.internName(a.key), out.internName(a.value), 0});
	}
	std::sort(out.functionAttrs.begin(), out.functionAttrs.end(), [&](const auto& a, const auto& b) {
		return std::make_tuple(a.function, out.name(a.keyNameId)) < std::make_tuple(b.function, out.name(b.keyNameId));
	});
	out.rebuildIndexes();
	return out;
}

} // namespace nautilus::passes
