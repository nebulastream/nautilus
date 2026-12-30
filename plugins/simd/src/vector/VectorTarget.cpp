#include "vector/VectorTarget.hpp"
#include <algorithm>
#include <string>

namespace nautilus::simd {

using nir::TypeId;
using simd::VOp;

namespace {

using Isa = VectorTarget::Isa;

/// The widest instruction set of this CPU that a lowering exists for.
Isa hostIsa() {
#if defined(__x86_64__) || defined(_M_X64)
	static const Isa isa = [] {
		__builtin_cpu_init();
		if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw") &&
		    __builtin_cpu_supports("avx512dq") && __builtin_cpu_supports("avx512vl") &&
		    __builtin_cpu_supports("bmi2") && __builtin_cpu_supports("popcnt") && __builtin_cpu_supports("fma")) {
			return Isa::Avx512;
		}
		if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("popcnt") && __builtin_cpu_supports("fma")) {
			return Isa::Avx2;
		}
		return Isa::None;
	}();
	return isa;
#elif defined(__aarch64__) || defined(_M_ARM64)
	return Isa::Neon;
#else
	return Isa::None;
#endif
}

uint32_t bytesOf(Isa isa) {
	switch (isa) {
	case Isa::Neon:
		return 16;
	case Isa::Avx2:
		return 32;
	case Isa::Avx512:
		return 64;
	default:
		return 0;
	}
}

} // namespace

bool VectorTarget::fits(simd::Shape shape) const {
	const uint32_t size = shape.isMask() ? 1 : shape.bytes();
	if (shape.lanes == 2 && (isa == Isa::Avx2 || isa == Isa::Avx512)) {
		return shape.isMask() || nir::sizeOf(shape.elem) >= 4;
	}
	switch (isa) {
	case Isa::Neon:
		return shape.lanes <= 4 && size <= 16;
	case Isa::Avx2:
		return (shape.lanes == 4 || shape.lanes == 8) && size <= 32;
	case Isa::Avx512:
		return shape.lanes >= 4 && size <= 64;
	default:
		return isa == Isa::Llvm || isa == Isa::Memory || isa == Isa::Wasm;
	}
}

bool VectorTarget::legal(VOp op, TypeId elem, uint8_t flags, TypeId from) const {
	if (isa == Isa::None || isa == Isa::Memory) {
		return false;
	}
	if (isa == Isa::Llvm) {
		return (op != VOp::Scatter || flags == 0) && op != VOp::Min && op != VOp::Max &&
		       (op != VOp::Reduce || !nir::isFloat(elem));
	}
	if (isa == Isa::Wasm) {
		// (the float to integer casts saturate, and there are none to narrow integers)
		const auto kind = nir::castKind(flags);
		return op != VOp::Fma && op != VOp::Scatter && !(op == VOp::Mul && elem == TypeId::I8) &&
		       !(op == VOp::Insert && elem == TypeId::Bool) &&
		       !(op == VOp::Cast && (kind == nir::CastKind::FpToSi || kind == nir::CastKind::FpToUi) &&
		         nir::sizeOf(elem) < 4);
	}
	const uint32_t size = nir::sizeOf(elem);
	const bool wide = size >= 4, mask = elem == TypeId::Bool, avx512 = isa == Isa::Avx512,
	           x86 = isa == Isa::Avx2 || avx512;
	switch (op) {
	case VOp::Mul:
		// NEON has no 64-bit multiplication, x86 no 8-bit one
		return size != 1 && !(isa == Isa::Neon && elem == TypeId::I64);
	case VOp::Min:
	case VOp::Max:
		return x86 && wide && (avx512 || elem != TypeId::I64);
	case VOp::Shuffle:
		return wide || isa == Isa::Neon;
	case VOp::Shl:
		return wide;
	case VOp::Shr:
		return wide && !(isa == Isa::Avx2 && elem == TypeId::I64 && !nir::hasUnsignedBit(flags));
	case VOp::Cast: {
		const uint32_t fromSize = nir::sizeOf(from);
		switch (nir::castKind(flags)) {
		case nir::CastKind::Sext:
		case nir::CastKind::Zext:
		case nir::CastKind::Trunc:
		case nir::CastKind::FpExt:
		case nir::CastKind::FpTrunc:
		case nir::CastKind::Bitcast:
			return true;
		case nir::CastKind::SiToFp:
			if (isa == Isa::Neon) {
				return fromSize >= 4 && size >= fromSize;
			}
			return avx512 ? fromSize >= 4 : from == TypeId::I32;
		case nir::CastKind::UiToFp:
			return (avx512 || (isa == Isa::Neon && size >= fromSize)) && fromSize >= 4;
		default: // saturating float to integer
			return (avx512 || isa == Isa::Neon) && wide;
		}
	}
	case VOp::LoadMasked:
	case VOp::StoreMasked:
		return avx512 || (isa == Isa::Avx2 && wide);
	case VOp::StorePacked:
		return avx512 || wide;
	case VOp::Gather:
		return isa != Isa::Neon && wide;
	case VOp::Scatter:
		// an add must see what the lanes before it wrote, which is what scalar code does
		return avx512 && wide && flags == 0;
	case VOp::Reduce:
		return nir::isFloat(elem) ? x86 : wide && (flags == 0 || avx512);
	case VOp::Insert:
		return !mask;
	default:
		return true;
	}
}

bool (*tbcStitchesCode)(const engine::Options& options) = nullptr;

VectorTarget vectorTargetOf(std::string_view backend, const engine::Options& options) {
	Isa isa = hostIsa();
	VectorTarget target;
	const auto wanted = options.getOptionOrDefault<std::string>("simd.isa", "auto");
	if (wanted == "scalar") {
		// every backend can compile the expansion
		target.bytes = simd::MAX_BYTES;
		return target;
	}
	if (wanted == "avx2" && isa == Isa::Avx512) {
		isa = Isa::Avx2;
	}
	target.bytes = bytesOf(isa);
	// (measured on Neoverse cores: from 0.3 to 2 times the speed of the scalar loop, mostly below 1)
	target.slowLanes = isa == Isa::Neon && wanted != "neon" && backend != "tbc";
	if (!options.getOptionOrDefault<bool>(std::string(backend) + ".enableIntrinsics", true)) {
		target.bytes = 0;
	} else if (backend == "mlir") {
		target.isa = Isa::Llvm;
		target.vectorizesItself = true;
	} else if (backend == "wasm") {
		// not a matter of this machine: the instructions are part of WebAssembly
		target.isa = Isa::Wasm;
		target.bytes = 32;
		target.slowLanes = false;
		target.slowGathers = wanted != "calls"; // (which is for tests)
	} else if (backend == "asmjit") {
		target.isa = isa;
	} else {
		// (many loops with vectors would pay in `tbc` too, but not all, and the cost model does not know its calls)
		target.isa = backend == "tbc" ? Isa::Memory : Isa::None;
		target.bytes = backend == "tbc" && wanted == "calls" ? simd::MAX_BYTES : 0;
		if (wanted != "calls") {
			// (copy-and-patch code has cheap scalar instructions, but its calls cost what they do in the interpreter)
			target.callLanes = tbcStitchesCode != nullptr && tbcStitchesCode(options) ? 8 : 4;
		}
	}
	return target;
}

uint32_t hostVectorBytes() {
#if defined(__x86_64__) || defined(_M_X64)
	if (hostIsa() == Isa::None) {
		// LLVM uses 32 bytes for floats without AVX2
		return __builtin_cpu_supports("avx") ? 32 : 16;
	}
#endif
	return std::max(bytesOf(hostIsa()), 16u);
}

} // namespace nautilus::simd
