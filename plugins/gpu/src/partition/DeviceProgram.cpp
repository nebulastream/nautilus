#include "partition/DeviceProgram.hpp"
#include "codegen/DeviceBuiltins.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/tracing/FunctionNameCache.hpp"
#include <algorithm>
#include <bit>
#include <set>

namespace nautilus::gpu {

using nir::CalleeKind;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
using passes::MInst;
using passes::MutableFunction;

std::string_view intrinsicOf(const nir::Module& module, const nir::CalleeRecord& callee) {
	if (callee.kind != static_cast<uint8_t>(CalleeKind::Intrinsic) || callee.target >= module.extensions.size()) {
		return {};
	}
	const auto text = module.name(module.extensions[callee.target].nameId);
	std::string_view name;
	uint32_t version = 0;
	return ext::splitNameVersion(text, name, version) ? name : text;
}

void deviceRuleViolated(std::string_view code, std::string_view function, const std::string& message) {
	throw GPUCompileError(std::string(code) + ": device function '" + std::string(function) + "' " + message);
}

std::vector<std::string> intrinsicsOfCallees(const nir::Module& module, const engine::Options& options) {
	auto& registry = ext::ExtensionRegistry::instance();
	std::vector<std::string> names(module.callees.size());
	const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options);
	for (uint32_t c = 0; c < module.callees.size(); ++c) {
		const auto& callee = module.callees[c];
		if (callee.kind == static_cast<uint8_t>(CalleeKind::Intrinsic)) {
			names[c] = intrinsicOf(module, callee);
		} else if (callee.kind == static_cast<uint8_t>(CalleeKind::External)) {
			const auto* address = compiler::nirbackend::resolvePointer(module, callee.target, host);
			if (const auto id = registry.findIntrinsicByFallback(address)) {
				names[c] = registry.intrinsic(*id)->name;
			}
		}
	}
	return names;
}

namespace {

bool is(const MInst& mi, Op op) {
	return mi.inst.op == static_cast<uint16_t>(op);
}

MInst make(MutableFunction& fn, const MInst& at, Op op, TypeId type, uint8_t flags, Ref a, Ref b, Ref c) {
	MInst mi;
	mi.inst = {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, a, b, c};
	mi.uid = fn.freshUid();
	mi.location = at.location;
	mi.region = at.region;
	return mi;
}

/// Replaces an integer division whose divisor may be 0 (or, signed, whose quotient may overflow) by one that cannot
/// trap. A device cannot raise an exception, and what it computes for such a division differs between devices; here
/// `a / 0` is 0, `a % 0` is `a`, and the signed overflow wraps, on every device.
void appendTotalDivision(MutableFunction& fn, const MInst& division, nir::Module& tables, std::vector<MInst>& out) {
	const auto type = static_cast<TypeId>(division.inst.type);
	const bool isUnsigned = nir::isUnsignedCoreOp(division.inst);
	const bool rem = is(division, Op::Rem);
	const auto a = division.inst.a, b = division.inst.b;
	const uint32_t bits = nir::sizeOf(type) * 8;
	const uint64_t mask = bits == 64 ? ~0ull : (1ull << bits) - 1;
	auto constant = [&](uint64_t v) {
		return tables.consts.intern(type, nir::Provenance::Literal, v & mask);
	};
	auto append = [&](Op op, TypeId t, uint8_t flags, Ref x, Ref y, Ref z) {
		out.push_back(make(fn, division, op, t, flags, x, y, z));
		return out.back().uid;
	};
	MInst plain = division;
	plain.inst.flags &= static_cast<uint8_t>(~2u); // no longer checked, so it has no unwind entry
	plain.inst.c = 0;
	const bool constantDivisor = nir::isConstRef(b);
	const uint64_t divisor = constantDivisor ? tables.consts.record(b).bits & mask : 0;
	if (constantDivisor && divisor != 0 && (isUnsigned || divisor != mask)) {
		out.push_back(plain);
		return;
	}
	constexpr uint8_t equal = 0;
	const auto isZero = append(Op::Cmp, TypeId::Bool, equal, b, constant(0), 0);
	auto isSpecial = isZero;
	if (!isUnsigned) {
		const auto isMinimum = append(Op::Cmp, TypeId::Bool, equal, a, constant(1ull << (bits - 1)), 0);
		const auto isMinusOne = append(Op::Cmp, TypeId::Bool, equal, b, constant(mask), 0);
		const auto overflows = append(Op::And, TypeId::Bool, 0, isMinimum, isMinusOne, 0);
		isSpecial = append(Op::Or, TypeId::Bool, 0, isZero, overflows, 0);
	}
	const auto safe = append(Op::Select, type, 0, isSpecial, constant(1), b);
	plain.uid = fn.freshUid();
	plain.inst.b = safe;
	out.push_back(plain);
	// the final value has the name of the division, so that its uses stay as they are
	MInst result = make(fn, division, Op::Select, type, 0, isZero, rem ? a : constant(0), plain.uid);
	result.uid = division.uid;
	out.push_back(result);
}

} // namespace

DeviceCode::DeviceCode(const nir::Module& in, std::vector<uint32_t> kernels, const std::vector<std::string>& intrinsics,
                       DeviceKind kind)
    : in_(in), intrinsics_(intrinsics), kind_(kind) {
	std::vector<char> state(in.functions.size(), 0);
	for (auto f : kernels) {
		const auto& record = in.functions[f];
		const auto& signature = in.signatures[record.signature];
		DeviceProgram::Kernel kernel;
		kernel.name = in.name(record.nameId);
		kernel.function = f;
		if (nir::typeOf(signature.result) != TypeId::Void) {
			deviceRuleViolated("NAUT-G002", kernel.name, "is a kernel and returns a value; write it to a buffer");
		}
		for (uint32_t i = 0; i < signature.paramCount; ++i) {
			const auto type = nir::typeOf(in.paramType(signature, i));
			kernel.params.push_back({type == TypeId::Ptr, static_cast<uint8_t>(nir::sizeOf(type))});
		}
		kernels_.push_back(std::move(kernel));
		visit(f, state);
	}
	placeSharedMemory();
}

std::string DeviceCode::where(uint32_t f, const MInst& mi) const {
	(void) f;
	if (mi.location == NONE || mi.location >= in_.debugLocations.size()) {
		return {};
	}
	const auto& location = in_.debugLocations[mi.location];
	return " (" + std::string(in_.debugName(location.file)) + ":" + std::to_string(location.line) + ")";
}

void DeviceCode::visit(uint32_t f, std::vector<char>& state) {
	constexpr char open = 1, done = 2;
	if (state[f] == done) {
		return;
	}
	const auto name = in_.name(in_.functions[f].nameId);
	if (state[f] == open) {
		deviceRuleViolated("NAUT-G004", name, "is recursive; device code has no call stack for that, use a loop");
	}
	state[f] = open;
	const auto fn = passes::decode(in_, f);
	// The calls first: a launch in device code takes the address of its kernel, and it is the launch that the message
	// is to name.
	for (const bool calls : {true, false}) {
		for (const auto& block : fn.blocks) {
			// nothing in device code unwinds
			for (const auto& mi : block.insts) {
				if (!block.isPad() && is(mi, Op::Call) == calls) {
					check(f, mi);
				}
			}
		}
	}
	for (const auto& block : fn.blocks) {
		if (block.isPad()) {
			continue;
		}
		for (const auto& mi : block.insts) {
			if (is(mi, Op::Call) && in_.callees[mi.inst.a].kind == static_cast<uint8_t>(CalleeKind::Internal)) {
				visit(in_.callees[mi.inst.a].target, state);
			}
		}
	}
	state[f] = done;
	functions_.push_back(f);
}

void DeviceCode::check(uint32_t f, const MInst& mi) const {
	const auto name = in_.name(in_.functions[f].nameId);
	switch (static_cast<Op>(mi.inst.op)) {
	case Op::Call:
		break;
	case Op::CallIndirect:
	case Op::FuncAddr:
		deviceRuleViolated("NAUT-G003", name,
		                   "uses a function pointer, which device code does not have" + where(f, mi));
	case Op::BindAddr:
		deviceRuleViolated("NAUT-G003", name,
		                   "uses a runtime binding; read it in host code and pass it as a kernel argument" +
		                       where(f, mi));
	default:
		if (!nir::isCoreOp(mi.inst.op)) {
			const auto* info = ext::ExtensionRegistry::instance().op(mi.inst.op);
			deviceRuleViolated("NAUT-G003", name,
			                   "uses the operation '" + (info != nullptr ? info->name : std::string("of a plugin")) +
			                       "', which device code does not have" + where(f, mi));
		}
		return;
	}
	const auto& callee = in_.callees[mi.inst.a];
	if (callee.kind == static_cast<uint8_t>(CalleeKind::Internal)) {
		return;
	}
	const auto& intrinsic = intrinsics_[mi.inst.a];
	if (codegen::isLaunch(intrinsic) || codegen::isHostOperation(intrinsic)) {
		deviceRuleViolated("NAUT-G005", name, "calls " + intrinsic + ", which only host code can do" + where(f, mi));
	}
	if (!codegen::isDeviceFunction(intrinsic)) {
		std::string target = intrinsic;
		if (target.empty() && callee.kind == static_cast<uint8_t>(CalleeKind::External) &&
		    in_.pointers[callee.target].mode == static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
			target =
			    tracing::resolveFunctionName(reinterpret_cast<void*>(in_.pointers[callee.target].address)).demangled;
		}
		deviceRuleViolated("NAUT-G001", name,
		                   "calls the host function " + (target.empty() ? "of another module" : "'" + target + "'") +
		                       where(f, mi) +
		                       ". Device code can call nautilus functions, the functions of nautilus/std/cmath.h and "
		                       "the operations of nautilus/gpu/gpu.hpp");
	}
	if (codegen::interleavesThreads(intrinsic) && kind_ == DeviceKind::Cpu) {
		deviceRuleViolated("NAUT-G006", name,
		                   "uses " + intrinsic + where(f, mi) +
		                       ", but gpu.device=cpu runs the threads of a block one after the other. Use "
		                       "gpu.device=emulator for barriers, shared memory and warp operations on the host");
	}
	if (intrinsic == "gpu.shared_alloca" && !(nir::isConstRef(mi.list[1]) && nir::isConstRef(mi.list[2]))) {
		deviceRuleViolated("NAUT-G006", name,
		                   "allocates shared memory of a size that is not a constant" + where(f, mi));
	}
}

void DeviceCode::placeSharedMemory() {
	// what each function allocates, and which functions each kernel reaches
	struct Site {
		uint32_t uid, bytes, align;
	};
	std::map<uint32_t, std::vector<Site>> sites;
	std::map<uint32_t, std::set<uint32_t>> callees;
	std::set<uint32_t> interleaving;
	for (auto f : functions_) {
		const auto fn = passes::decode(in_, f);
		for (const auto& block : fn.blocks) {
			for (const auto& mi : block.insts) {
				if (!is(mi, Op::Call) || block.isPad()) {
					continue;
				}
				const auto& callee = in_.callees[mi.inst.a];
				if (callee.kind == static_cast<uint8_t>(CalleeKind::Internal)) {
					callees[f].insert(callee.target);
					continue;
				}
				const auto& intrinsic = intrinsics_[mi.inst.a];
				if (codegen::interleavesThreads(intrinsic)) {
					interleaving.insert(f);
				}
				if (intrinsic == "gpu.shared_alloca") {
					sites[f].push_back({mi.uid, static_cast<uint32_t>(in_.consts.record(mi.list[1]).bits),
					                    static_cast<uint32_t>(in_.consts.record(mi.list[2]).bits)});
				}
			}
		}
	}
	std::vector<std::set<uint32_t>> reached;
	std::map<uint32_t, uint32_t> users;
	for (const auto& kernel : kernels_) {
		std::set<uint32_t> set;
		std::vector<uint32_t> work {kernel.function};
		while (!work.empty()) {
			const auto f = work.back();
			work.pop_back();
			if (set.insert(f).second) {
				work.insert(work.end(), callees[f].begin(), callees[f].end());
			}
		}
		for (auto f : set) {
			++users[f];
		}
		reached.push_back(std::move(set));
	}
	// A function has one body, so its arrays have one place in every kernel that calls it. The functions that several
	// kernels call come first, at offsets all of them agree on; the ones of a single kernel follow.
	std::map<uint32_t, uint32_t> endOf;
	auto place = [&](uint32_t f, uint64_t offset) {
		for (const auto& site : sites[f]) {
			const uint64_t align = std::max(site.align, 1u);
			offset = (offset + align - 1) / align * align;
			sharedOffsets_[{f, site.uid}] = static_cast<uint32_t>(offset);
			offset += site.bytes;
			if (offset > UINT32_MAX / 2) {
				deviceRuleViolated("NAUT-G006", in_.name(in_.functions[f].nameId), "allocates too much shared memory");
			}
		}
		endOf[f] = static_cast<uint32_t>(offset);
		return static_cast<uint32_t>(offset);
	};
	uint32_t common = 0;
	for (auto f : functions_) {
		if (users[f] > 1 && !sites[f].empty()) {
			common = place(f, common);
		}
	}
	for (size_t k = 0; k < kernels_.size(); ++k) {
		uint32_t end = 0;
		for (auto f : reached[k]) {
			if (users[f] > 1 && !sites[f].empty()) {
				end = std::max(end, endOf[f]);
			}
			kernels_[k].interleaves |= interleaving.contains(f);
		}
		for (auto f : reached[k]) {
			if (users[f] == 1 && !sites[f].empty()) {
				end = place(f, end);
			}
		}
		kernels_[k].sharedBytes = end;
	}
}

MutableFunction DeviceCode::lower(uint32_t f, nir::Module& tables) const {
	auto fn = passes::decode(in_, f);
	std::erase_if(fn.blocks, [](const passes::MBlock& b) { return b.isPad(); });
	for (auto& block : fn.blocks) {
		std::vector<MInst> insts;
		insts.reserve(block.insts.size());
		for (auto& mi : block.insts) {
			const auto type = static_cast<TypeId>(mi.inst.type);
			if ((is(mi, Op::Div) || is(mi, Op::Rem)) && nir::isInteger(type)) {
				appendTotalDivision(fn, mi, tables, insts);
				continue;
			}
			if (is(mi, Op::Call)) {
				const auto argc = mi.list[0];
				mi.list[1 + argc] = nir::NO_UNWIND;
				mi.list[2 + argc] = NONE;
				if (const auto it = sharedOffsets_.find({f, mi.uid}); it != sharedOffsets_.end()) {
					mi.list[3] = tables.consts.intern(TypeId::I32, nir::Provenance::Literal, it->second);
				}
			}
			insts.push_back(std::move(mi));
		}
		block.insts = std::move(insts);
	}
	return fn;
}

DeviceProgram DeviceCode::program() const {
	DeviceProgram result;
	nir::Module m = passes::copyForRewrite(in_);
	m.functionAttrs.clear();
	m.imports.clear();
	m.debugLocations.clear();
	m.debugRegions.clear();
	m.debugFunctions.clear();
	m.debugParamNames.clear();

	std::map<uint32_t, uint32_t> newIndex;
	std::vector<MutableFunction> bodies;
	for (auto f : functions_) {
		newIndex[f] = static_cast<uint32_t>(bodies.size());
		bodies.push_back(lower(f, m));
		auto& fn = bodies.back();
		const bool isKernel =
		    std::any_of(kernels_.begin(), kernels_.end(), [&](const auto& k) { return k.function == f; });
		fn.record.visibility = static_cast<uint8_t>(isKernel ? nir::Visibility::Exported : nir::Visibility::Internal);
		fn.hasLocations = fn.hasRegions = false;
	}
	std::map<uint32_t, uint32_t> calleeIndex;
	std::vector<nir::CalleeRecord> callees;
	for (auto& fn : bodies) {
		for (auto& block : fn.blocks) {
			for (auto& mi : block.insts) {
				if (!is(mi, Op::Call)) {
					continue;
				}
				const auto [it, isNew] = calleeIndex.emplace(mi.inst.a, static_cast<uint32_t>(callees.size()));
				if (isNew) {
					auto record = in_.callees[mi.inst.a];
					if (record.kind == static_cast<uint8_t>(CalleeKind::Internal)) {
						record.target = newIndex.at(record.target);
					} else {
						// a name instead of an address: the code of a kernel is the same in every process
						const auto nameId = m.internName(intrinsics_[mi.inst.a] + "@1");
						auto known = std::find_if(m.extensions.begin(), m.extensions.end(), [&](const auto& e) {
							return e.nameId == nameId && e.kind == static_cast<uint8_t>(nir::ExtensionKind::Intrinsic);
						});
						record.kind = static_cast<uint8_t>(CalleeKind::Intrinsic);
						record.target = static_cast<uint32_t>(known - m.extensions.begin());
						record.attrs = nir::AttrNoUnwind;
						if (known == m.extensions.end()) {
							m.extensions.push_back({nameId, static_cast<uint8_t>(nir::ExtensionKind::Intrinsic), {}});
						}
					}
					callees.push_back(record);
				}
				mi.inst.a = it->second;
			}
		}
	}
	m.callees = std::move(callees);
	m.rebuildIndexes();
	for (const auto& fn : bodies) {
		passes::encode(fn, m);
	}
	result.module = nir::canonicalize(m, {.anonymous = true, .constAlign = {}});
	for (auto kernel : kernels_) {
		for (uint32_t f = 0; f < result.module.functions.size(); ++f) {
			if (result.module.functions[f].visibility == static_cast<uint8_t>(nir::Visibility::Exported) &&
			    result.module.name(result.module.functions[f].nameId) == kernel.name) {
				kernel.function = f;
			}
		}
		result.kernels.push_back(std::move(kernel));
	}
	return result;
}

} // namespace nautilus::gpu
