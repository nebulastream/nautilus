#include "nautilus/passes/MutableFunction.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace nautilus::passes {

using nir::CalleeKind;
using nir::NONE;
using nir::Op;
using nir::Ref;

namespace {

constexpr size_t MAX_NOTES = 256;
/// What an imported callee's closure (its body and the internal functions of its exporter that the body reaches) may
/// have when it is copied into the importer.
constexpr size_t MAX_CLOSURE_FUNCTIONS = 16;

bool isOp(const MInst& mi, Op op) {
	return mi.inst.op == static_cast<uint16_t>(op);
}

/// The unwind entry of a may-throw instruction, or null.
uint32_t* unwindSlot(MInst& mi) {
	switch (static_cast<Op>(mi.inst.op)) {
	case Op::Call:
	case Op::CallIndirect:
		return &nir::callList(mi.list).unwind();
	case Op::Div:
	case Op::Rem:
		return nir::isChecked(mi.inst.flags) ? &mi.inst.c : nullptr;
	default:
		return nullptr;
	}
}

/// The strongly connected components of a graph, callees first (Tarjan, iterative).
struct Components {
	std::vector<std::vector<uint32_t>> order; ///< components in the order they complete: a callee before its callers
	std::vector<char> recursive;              ///< per node: in a cycle
};

Components stronglyConnected(const std::vector<std::vector<uint32_t>>& edges) {
	const auto n = static_cast<uint32_t>(edges.size());
	Components result;
	result.recursive.assign(n, 0);
	std::vector<uint32_t> index(n, NONE), low(n, 0), stack;
	std::vector<char> onStack(n, 0);
	uint32_t counter = 0;
	struct Frame {
		uint32_t node;
		size_t next;
	};
	for (uint32_t root = 0; root < n; ++root) {
		if (index[root] != NONE) {
			continue;
		}
		std::vector<Frame> frames {{root, 0}};
		index[root] = low[root] = counter++;
		stack.push_back(root);
		onStack[root] = 1;
		while (!frames.empty()) {
			auto& frame = frames.back();
			const uint32_t v = frame.node;
			if (frame.next < edges[v].size()) {
				const uint32_t w = edges[v][frame.next++];
				if (index[w] == NONE) {
					index[w] = low[w] = counter++;
					stack.push_back(w);
					onStack[w] = 1;
					frames.push_back({w, 0});
				} else if (onStack[w]) {
					low[v] = std::min(low[v], index[w]);
				}
				continue;
			}
			if (low[v] == index[v]) {
				std::vector<uint32_t> component;
				uint32_t w;
				do {
					w = stack.back();
					stack.pop_back();
					onStack[w] = 0;
					component.push_back(w);
				} while (w != v);
				const bool cycle =
				    component.size() > 1 || std::find(edges[v].begin(), edges[v].end(), v) != edges[v].end();
				if (cycle) {
					for (uint32_t c : component) {
						result.recursive[c] = 1;
					}
				}
				result.order.push_back(std::move(component));
			}
			frames.pop_back();
			if (!frames.empty()) {
				low[frames.back().node] = std::min(low[frames.back().node], low[v]);
			}
		}
	}
	return result;
}

/// Copies the closure of an exported function of another module into the importer (13 §4.4.3): the function and the
/// internal functions of its module that it reaches, as internal functions of the importer. A function that uses
/// `bind.addr` stays with its module, and so do extension operations and imported callees (a later version may lift
/// the last two).
/// What the pass looks up in an exporter for every import of it: made once per exporter, so that a module with many
/// imports does not search the exporter's functions and attributes for each of them.
struct ExporterIndex {
	explicit ExporterIndex(const nir::Module& e) : withAttributes(e.functions.size(), 0) {
		for (uint32_t f = 0; f < e.functions.size(); ++f) {
			if (e.functions[f].visibility == static_cast<uint8_t>(nir::Visibility::Exported)) {
				exported.insert_or_assign(e.name(e.functions[f].nameId), f);
			}
		}
		for (const auto& fa : e.functionAttrs) {
			if (fa.function < withAttributes.size()) {
				withAttributes[fa.function] = 1;
			}
		}
	}
	std::unordered_map<std::string_view, uint32_t> exported; ///< by name (views of the exporter's names)
	std::vector<char> withAttributes;                        ///< per function: it has function attributes
};

class Transplant {
public:
	/// `taken` has the names of the functions of the importer, and gets those of the copies.
	Transplant(const nir::Module& exporter, const ExporterIndex& index, std::string exporterName, nir::Module& importer,
	           std::vector<MutableFunction>& functions, std::unordered_set<std::string>& taken)
	    : e_(exporter), index_(index), exporterName_(std::move(exporterName)), m_(importer), functions_(functions),
	      taken_(taken) {
	}

	/// The functions to copy for `root`, or why not.
	bool plan(uint32_t root, uint32_t maxInsts, std::string& why) {
		std::set<uint32_t> seen {root};
		std::vector<uint32_t> work {root};
		size_t total = 0;
		while (!work.empty()) {
			const uint32_t f = work.back();
			work.pop_back();
			closure_.push_back(f);
			if (closure_.size() > MAX_CLOSURE_FUNCTIONS) {
				why = "the callee reaches too many functions of its module";
				return false;
			}
			if (index_.withAttributes[f]) {
				why = "a function of its closure has function attributes";
				return false;
			}
			total += e_.functions[f].instCount;
			for (const auto& inst : e_.functionInsts(f)) {
				if (inst.op >= nir::FIRST_EXTENSION_OP) {
					why = "its body has an extension operation";
					return false;
				}
				if (inst.op == static_cast<uint16_t>(Op::BindAddr)) {
					why = "its body or a function it calls uses bind.addr, which resolves against its own module";
					return false;
				}
				if (inst.op == static_cast<uint16_t>(Op::Call) || inst.op == static_cast<uint16_t>(Op::FuncAddr)) {
					const auto& callee = e_.callees[inst.a];
					if (callee.kind == static_cast<uint8_t>(CalleeKind::Imported)) {
						why = "its body calls an import of its own module";
						return false;
					}
					if (callee.kind == static_cast<uint8_t>(CalleeKind::Internal) &&
					    seen.insert(callee.target).second) {
						work.push_back(callee.target);
					}
				}
			}
		}
		if (total > static_cast<size_t>(maxInsts) * 4) {
			why = "the callee and the functions it reaches are too large";
			return false;
		}
		return true;
	}

	/// Copies the planned closure; returns the callee index of the root in the importer.
	uint32_t copy(uint32_t root, bool locations, bool regions) {
		uint32_t next = static_cast<uint32_t>(functions_.size());
		for (uint32_t f : closure_) {
			fnIndex_[f] = next++;
		}
		functions_.resize(next);
		for (uint32_t f : closure_) {
			auto fn = decode(e_, f);
			// the debug sections of the exporter are not the importer's: its instructions have no location
			fn.hasLocations = locations;
			fn.hasRegions = regions;
			for (auto& b : fn.blocks) {
				for (auto& mi : b.insts) {
					mi.location = mi.region = NONE;
					remap(mi);
				}
			}
			fn.record.nameId = m_.internName(uniqueName(e_.name(fn.record.nameId)));
			fn.record.signature = signature(fn.record.signature);
			fn.record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
			functions_[fnIndex_[f]] = std::move(fn);
		}
		const auto& fr = e_.functions[root];
		nir::CalleeRecord rec {};
		rec.kind = static_cast<uint8_t>(CalleeKind::Internal);
		rec.target = fnIndex_.at(root);
		rec.signature = signature(fr.signature);
		rec.attrs = fr.attrs & nir::GUARANTEE_MASK;
		return m_.internCallee(rec);
	}

private:
	std::string uniqueName(std::string_view name) {
		const std::string candidate = exporterName_ + "::" + std::string(name);
		std::string unique = candidate;
		for (int i = 1; !taken_.insert(unique).second; ++i) {
			unique = candidate + "#" + std::to_string(i);
		}
		return unique;
	}

	uint32_t signature(uint32_t s) {
		const auto& rec = e_.signatures[s];
		std::vector<nir::TypeWord> params(e_.extra.begin() + rec.paramTypes,
		                                  e_.extra.begin() + rec.paramTypes + rec.paramCount);
		return m_.internSignature(rec.result, params);
	}

	uint32_t pointer(uint32_t p) {
		if (p == NONE) {
			return NONE;
		}
		auto rec = e_.pointers[p];
		if (rec.nameId != NONE && rec.nameId != 0) {
			rec.nameId = m_.internName(e_.name(rec.nameId));
		}
		return m_.internPointer(rec);
	}

	Ref constant(Ref r) {
		return copyConstant(m_.consts, e_.consts, r);
	}

	uint32_t callee(uint32_t c) {
		nir::CalleeRecord rec = e_.callees[c];
		rec.signature = signature(rec.signature);
		switch (static_cast<CalleeKind>(rec.kind)) {
		case CalleeKind::Internal:
			rec.target = fnIndex_.at(rec.target);
			break;
		case CalleeKind::External:
			rec.target = pointer(rec.target);
			break;
		default:
			break; // an intrinsic is identified by the process's registry
		}
		return m_.internCallee(rec);
	}

	void remap(MInst& mi) {
		forEachValue(mi, [&](Ref& r) {
			if (nir::isConstRef(r)) {
				r = constant(r);
			}
		});
		switch (static_cast<Op>(mi.inst.op)) {
		case Op::Call:
			mi.inst.a = callee(mi.inst.a);
			if (uint32_t& thunk = nir::callList(mi.list).thunk(); thunk != NONE) {
				thunk = pointer(thunk);
			}
			break;
		case Op::CallIndirect:
			mi.inst.b = signature(mi.inst.b);
			if (uint32_t& thunk = nir::callList(mi.list).thunk(); thunk != NONE) {
				thunk = pointer(thunk);
			}
			break;
		case Op::FuncAddr:
			mi.inst.a = callee(mi.inst.a);
			break;
		case Op::DataAddr: {
			const auto& d = e_.data[mi.inst.a];
			mi.inst.a = m_.internData(std::span<const std::byte>(e_.dataBytes).subspan(d.byteOffset, d.size), d.align);
			break;
		}
		case Op::PtrConst:
			mi.inst.a = pointer(mi.inst.a);
			break;
		default:
			break;
		}
	}

	const nir::Module& e_;
	const ExporterIndex& index_;
	std::string exporterName_;
	nir::Module& m_;
	std::vector<MutableFunction>& functions_;
	std::unordered_set<std::string>& taken_;
	std::vector<uint32_t> closure_;
	std::map<uint32_t, uint32_t> fnIndex_;
};

class InlinePass final : public Pass {
public:
	explicit InlinePass(InlineConfig config) : config_(config) {
	}

	[[nodiscard]] std::string_view name() const override {
		return "inline";
	}

	std::optional<nir::Module> run(const nir::Module& in, PassContext& context) override {
		bool candidate = false;
		for (const auto& inst : in.insts) {
			if (inst.op == static_cast<uint16_t>(Op::Call)) {
				const auto kind = static_cast<CalleeKind>(in.callees[inst.a].kind);
				if (kind == CalleeKind::Internal ||
				    (kind == CalleeKind::Imported && config_.crossModule && context.imports != nullptr)) {
					candidate = true;
					break;
				}
			}
		}
		if (!candidate) {
			return std::nullopt;
		}
		context_ = &context;
		notes_ = 0;
		nir::Module out = copyForRewrite(in);
		out_ = &out;
		in_ = &in;
		functions_.clear();
		functions_.reserve(in.functions.size());
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			functions_.push_back(decode(in, f));
		}
		hasLocations_ = !functions_.empty() && functions_.front().hasLocations;
		hasRegions_ = !functions_.empty() && functions_.front().hasRegions;
		exporters_.clear();
		taken_.clear();

		uint64_t changes = 0;
		if (config_.crossModule && context.imports != nullptr) {
			changes += importCallees();
		}

		// callees first
		std::vector<std::vector<uint32_t>> edges(functions_.size());
		for (uint32_t f = 0; f < functions_.size(); ++f) {
			auto& targets = edges[f];
			for (const auto& b : functions_[f].blocks) {
				for (const auto& mi : b.insts) {
					if (isOp(mi, Op::Call)) {
						const auto& c = out.callees[mi.inst.a];
						if (c.kind == static_cast<uint8_t>(CalleeKind::Internal)) {
							targets.push_back(c.target);
						}
					}
				}
			}
			std::sort(targets.begin(), targets.end());
			targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
		}
		// (the functions that came from other modules have no attributes: `Transplant::plan`)
		withAttributes_.assign(functions_.size(), 0);
		for (const auto& fa : in.functionAttrs) {
			if (fa.function < withAttributes_.size()) {
				withAttributes_[fa.function] = 1;
			}
		}
		auto components = stronglyConnected(edges);
		recursive_ = std::move(components.recursive);
		sizes_.resize(functions_.size());
		for (uint32_t f = 0; f < functions_.size(); ++f) {
			sizes_[f] = functions_[f].instCount();
		}
		uint64_t inlined = 0;
		for (const auto& component : components.order) {
			for (uint32_t f : component) {
				inlined += inlineInto(f);
			}
		}
		changes += inlined;
		if (changes == 0) {
			return std::nullopt;
		}
		if (inlined != 0) {
			removeUnreachableFunctions(functions_, out);
		}
		for (const auto& fn : functions_) {
			encode(fn, out);
		}
		context.changes = changes;
		return out;
	}

private:
	bool wantNotes() const {
		return context_->notes != nullptr && notes_ < MAX_NOTES;
	}
	void note(std::string text) {
		if (wantNotes()) {
			context_->notes->push_back(std::move(text));
			++notes_;
		}
	}

	std::string functionName(uint32_t f) const {
		return std::string(out_->name(functions_[f].record.nameId));
	}

	/// Retargets the calls of imported callees whose body can be inlined to copies of that body.
	uint64_t importCallees() {
		struct Imported {
			uint32_t callee = NONE;
			uint32_t attrs = 0;
			bool used = false;
		};
		// the imported callees the module calls, in order of first use; copying a body grows `functions_`, so the calls
		// are visited only after all copies exist
		std::vector<Imported> byCallee(out_->callees.size());
		std::vector<uint32_t> used;
		for (const auto& fn : functions_) {
			for (const auto& block : fn.blocks) {
				for (const auto& mi : block.insts) {
					if (isOp(mi, Op::Call) &&
					    out_->callees[mi.inst.a].kind == static_cast<uint8_t>(CalleeKind::Imported) &&
					    !byCallee[mi.inst.a].used) {
						byCallee[mi.inst.a].used = true;
						used.push_back(mi.inst.a);
					}
				}
			}
		}
		if (used.empty()) {
			return 0;
		}
		for (const auto& fn : functions_) {
			taken_.emplace(out_->name(fn.record.nameId));
		}
		for (uint32_t calleeIndex : used) {
			const nir::CalleeRecord record = out_->callees[calleeIndex];
			auto& imported = byCallee[calleeIndex];
			tryImport(record, imported.callee, imported.attrs);
		}
		exporters_.clear(); // (the pass does not keep the exporters alive)
		taken_.clear();
		uint64_t count = 0;
		for (auto& fn : functions_) {
			for (auto& block : fn.blocks) {
				for (auto& mi : block.insts) {
					// (the copies call no imports, and their callees may be new ones)
					if (!isOp(mi, Op::Call) || mi.inst.a >= byCallee.size() || byCallee[mi.inst.a].callee == NONE) {
						continue;
					}
					if (out_->callees[mi.inst.a].kind != static_cast<uint8_t>(CalleeKind::Imported)) {
						continue;
					}
					const auto& imported = byCallee[mi.inst.a];
					mi.inst.a = imported.callee;
					if (nir::attrsImply(imported.attrs, nir::AttrNoUnwind)) {
						nir::callList(mi.list).unwind() = nir::NO_UNWIND;
					}
					++count;
				}
			}
		}
		return count;
	}

	void tryImport(const nir::CalleeRecord& callee, uint32_t& result, uint32_t& attrs) {
		const auto& import = in_->imports[callee.target];
		const std::string moduleName(in_->name(import.moduleNameId));
		const std::string functionName(in_->name(import.functionNameId));
		auto skip = [&](const std::string& why) {
			if (wantNotes()) {
				note("not inlined: import " + moduleName + "." + functionName + ": " + why);
			}
		};
		auto exporter = context_->imports->exporter(*in_, callee.target);
		if (!exporter.module) {
			skip("the exporting module keeps no NIR");
			return;
		}
		auto& index = exporters_[exporter.module.get()];
		if (!index.index) {
			index.module = exporter.module; // (kept: the index has views of its names)
			index.index = std::make_unique<ExporterIndex>(*exporter.module);
		}
		const auto found = index.index->exported.find(functionName);
		if (found == index.index->exported.end()) {
			skip("the exporter has no such export");
			return;
		}
		const uint32_t root = found->second;
		if (exporter.module->functions[root].instCount > config_.maxInsts) {
			skip("too large (" + std::to_string(exporter.module->functions[root].instCount) +
			     " instructions, ir.inline.maxInsts " + std::to_string(config_.maxInsts) + ")");
			return;
		}
		Transplant transplant(*exporter.module, *index.index, moduleName, *out_, functions_, taken_);
		std::string why;
		if (!transplant.plan(root, config_.maxInsts, why)) {
			skip(why);
			return;
		}
		result = transplant.copy(root, hasLocations_, hasRegions_);
		attrs = out_->callees[result].attrs;
		note("import " + moduleName + "." + functionName + ": body copied for inlining");
		if (context_->inlinedImports != nullptr) {
			context_->inlinedImports->push_back({callee.target, moduleName, functionName, exporter.hash});
		}
	}

	/// Why the call of `g` in `f` stays, or an empty string.
	std::string whyNot(uint32_t f, uint32_t g, size_t callerSize) const {
		if (g == f || recursive_[g]) {
			return "recursive";
		}
		if (g < withAttributes_.size() && withAttributes_[g]) {
			return "the callee has function attributes";
		}
		if (sizes_[g] > config_.maxInsts) {
			return "too large (" + std::to_string(sizes_[g]) + " instructions, ir.inline.maxInsts " +
			       std::to_string(config_.maxInsts) + ")";
		}
		if (callerSize + sizes_[g] > config_.maxCallerInsts) {
			return "the caller would grow beyond " + std::to_string(config_.maxCallerInsts) + " instructions";
		}
		return {};
	}

	/// The code that is still to be copied into the caller: the blocks of the caller itself, or of a callee that
	/// replaces a call, and the position in them.
	struct Source {
		std::vector<MBlock> blocks;
		size_t block = 0, inst = 0;
		/// The code of the first block continues the block that is being built (its arguments are gone), instead of
		/// starting one.
		bool merge = false;
		/// The block for the code after the call, if that is not the block the callee ends in.
		std::optional<MBlock> continuation;
	};

	/// Inlines the eligible calls of function `f`; returns how many.
	///
	/// The caller is built anew, instruction by instruction, from a stack of sources: a call that is inlined puts the
	/// callee's body on top, and when that is copied, the block with the call goes on. No instruction is moved more
	/// than once, however many calls the function has.
	uint64_t inlineInto(uint32_t f) {
		auto& caller = functions_[f];
		const auto candidate = [&](const MInst& mi) {
			return isOp(mi, Op::Call) && out_->callees[mi.inst.a].kind == static_cast<uint8_t>(CalleeKind::Internal);
		};
		const bool any = std::any_of(caller.blocks.begin(), caller.blocks.end(), [&](const MBlock& block) {
			return !block.isPad() && std::any_of(block.insts.begin(), block.insts.end(), candidate);
		});
		if (!any) {
			return 0;
		}
		size_t size = sizes_[f];
		uint64_t count = 0;
		std::vector<std::pair<uint32_t, Ref>> pending; // call uid, replacement
		std::vector<MBlock> result, callerPads, pads;
		std::vector<Source> sources;
		sources.emplace_back().blocks = std::move(caller.blocks);
		while (!sources.empty()) {
			auto& source = sources.back();
			if (source.block == source.blocks.size()) {
				if (source.continuation) {
					result.push_back(std::move(*source.continuation));
				}
				sources.pop_back();
				continue;
			}
			auto& block = source.blocks[source.block];
			if (source.inst == 0) {
				if (block.isPad()) {
					callerPads.push_back(std::move(block)); // (those of a callee went to `pads`)
					++source.block;
					continue;
				}
				if (!(source.merge && source.block == 0)) {
					auto& started = result.emplace_back();
					started.uid = block.uid;
					started.flags = block.flags;
					started.loop = block.loop;
					started.insts.reserve(block.insts.size());
				}
			}
			bool entered = false;
			while (source.inst < block.insts.size()) {
				auto& mi = block.insts[source.inst++];
				if (candidate(mi)) {
					const uint32_t g = out_->callees[mi.inst.a].target;
					const auto why = whyNot(f, g, size);
					if (why.empty()) {
						size += sizes_[g];
						++count;
						if (wantNotes()) {
							note("inlined: " + functionName(g) + " into " + functionName(f) + " (" +
							     std::to_string(sizes_[g]) + " instructions)");
						}
						const MInst call = std::move(mi);
						sources.push_back(expand(caller, call, functions_[g], result.back(), pads, pending));
						entered = true;
						break; // (`source` and `block` are gone)
					}
					if (wantNotes()) {
						note("not inlined: " + functionName(f) + " calls " + functionName(g) + ": " + why);
					}
				}
				result.back().insts.push_back(std::move(mi));
			}
			if (!entered) {
				++source.block;
				source.inst = 0;
			}
		}
		const auto append = [&](std::vector<MBlock>& blocks) {
			result.insert(result.end(), std::make_move_iterator(blocks.begin()), std::make_move_iterator(blocks.end()));
		};
		append(callerPads);
		append(pads);
		caller.blocks = std::move(result);
		sizes_[f] = caller.instCount();
		if (!pending.empty()) {
			std::vector<Ref> subst(caller.nextUid, NONE);
			for (auto [uid, replacement] : pending) {
				subst[uid] = replacement;
			}
			substitute(caller, subst);
		}
		return count;
	}

	/// The body of `callee` for the call `call` of `caller`, whose code before the call is in `before`: with fresh
	/// names, the arguments in place of the parameters, and the returns as jumps to the code after the call. The
	/// landing pads go to `pads`.
	Source expand(MutableFunction& caller, const MInst& call, const MutableFunction& callee, MBlock& before,
	              std::vector<MBlock>& pads, std::vector<std::pair<uint32_t, Ref>>& pending) {
		const uint32_t argc = call.list[0];
		const std::span<const Ref> args(call.list.data() + 1, argc);
		const uint32_t callUnwind = nir::callList(call.list).unwind();
		const bool hasResult = static_cast<nir::TypeId>(call.inst.type) != nir::TypeId::Void;

		const uint32_t uidBase = caller.nextUid;
		caller.nextUid += callee.nextUid;
		const uint32_t blockBase = caller.nextBlockUid;
		caller.nextBlockUid += callee.nextBlockUid;
		const auto allocaBase = static_cast<uint32_t>(caller.allocas.size());
		caller.allocas.insert(caller.allocas.end(), callee.allocas.begin(), callee.allocas.end());

		const MBlock& entry = callee.blocks[0];
		const uint16_t params = entry.argCount();
		bool entryHasPredecessors = false;
		size_t returns = 0, normalBlocks = 0;
		for (const auto& b : callee.blocks) {
			normalBlocks += b.isPad() ? 0 : 1;
			returns += isOp(b.terminator(), Op::Ret) ? 1 : 0;
			forEachSuccessor(b, [&](uint32_t uid) { entryHasPredecessors = entryHasPredecessors || uid == entry.uid; });
		}
		const bool merge = !entryHasPredecessors;
		// the parameters have the first uids; if the entry block is merged, the arguments replace them
		const auto valueOf = [&](Ref r) {
			return !nir::isValueRef(r) ? r : merge && r < params ? args[r] : uidBase + r;
		};
		const bool straight = merge && normalBlocks == 1 && returns == 1 && isOp(entry.terminator(), Op::Ret);

		Source source;
		source.merge = merge;
		MBlock cont;
		cont.uid = caller.freshBlockUid();
		if (hasResult && returns > 1) {
			MInst arg;
			arg.inst.op = static_cast<uint16_t>(Op::BlockArg);
			arg.inst.type = call.inst.type;
			arg.inst.a = 0;
			arg.uid = caller.freshUid();
			pending.emplace_back(call.uid, arg.uid);
			cont.insts.push_back(std::move(arg));
		}

		const auto copyInst = [&](const MInst& src, bool inPad) {
			MInst d = src;
			d.uid = uidBase + src.uid;
			if (isOp(src, Op::Ret)) {
				const Ref value = src.inst.a == NONE ? NONE : valueOf(src.inst.a);
				d.inst = {static_cast<uint16_t>(Op::Br), static_cast<uint8_t>(nir::TypeId::Void), 0, cont.uid, 0, 0};
				d.list = {0};
				if (hasResult && returns > 1) {
					d.list = {1, value};
				} else if (hasResult) {
					pending.emplace_back(call.uid, value);
				}
				return d;
			}
			if (isOp(src, Op::Resume) && inPad && callUnwind != nir::NO_UNWIND && callUnwind != nir::NO_CLEANUP) {
				// the caller's handler continues the unwinding
				d.inst.op = static_cast<uint16_t>(Op::Br);
				d.inst.a = callUnwind;
				d.list = {0};
				return d;
			}
			forEachValue(d, [&](Ref& r) { r = valueOf(r); });
			forEachBlock(d, [&](uint32_t& b) { b += blockBase; });
			if (uint32_t* slot = unwindSlot(d); slot != nullptr && *slot == nir::NO_CLEANUP && !inPad) {
				*slot = callUnwind; // the exception propagates to the caller's handler
			}
			if (isOp(d, Op::Alloca)) {
				d.inst.a += allocaBase;
			}
			return d;
		};
		for (size_t k = 0; k < callee.blocks.size(); ++k) {
			const MBlock& src = callee.blocks[k];
			const bool inPad = src.isPad();
			MBlock dst;
			dst.uid = blockBase + src.uid;
			dst.flags = src.flags;
			dst.loop = src.loop;
			dst.insts.reserve(src.insts.size());
			for (size_t i = k == 0 && merge ? params : 0; i < src.insts.size(); ++i) {
				dst.insts.push_back(copyInst(src.insts[i], inPad));
			}
			if (straight && k == 0) {
				dst.insts.pop_back(); // the return: the block with the call goes on
			}
			(inPad ? pads : source.blocks).push_back(std::move(dst));
		}
		if (!merge) {
			// the callee's entry has predecessors: it keeps its block arguments and the call's arguments flow into them
			MInst br;
			br.inst.op = static_cast<uint16_t>(Op::Br);
			br.inst.a = blockBase + entry.uid;
			br.uid = caller.freshUid();
			br.list.push_back(argc);
			br.list.insert(br.list.end(), args.begin(), args.end());
			before.insts.push_back(std::move(br));
		}
		if (!straight) {
			source.continuation = std::move(cont);
		}
		return source;
	}

	InlineConfig config_;
	PassContext* context_ = nullptr;
	const nir::Module* in_ = nullptr;
	nir::Module* out_ = nullptr;
	std::vector<MutableFunction> functions_;
	std::vector<size_t> sizes_; // instructions per function, with what was inlined into it
	std::vector<char> recursive_;
	std::vector<char> withAttributes_; // per function of the module as it came
	struct KnownExporter {
		std::shared_ptr<const nir::Module> module;
		std::unique_ptr<ExporterIndex> index;
	};
	std::unordered_map<const nir::Module*, KnownExporter> exporters_;
	std::unordered_set<std::string> taken_; // the names of the functions, once a body is copied from another module
	size_t notes_ = 0;
	bool hasLocations_ = false;
	bool hasRegions_ = false;
};

} // namespace

std::unique_ptr<Pass> makeInlinePass(InlineConfig config) {
	return std::make_unique<InlinePass>(config);
}

} // namespace nautilus::passes
