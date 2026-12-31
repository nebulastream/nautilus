// Every vector operation on every vector type, on every backend: what the vectorizer does not write as
// well, since a front end may. The reference is the evaluator of the tests.
#include "common/VectorEval.hpp"
#include "common/VectorKernels.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/options.hpp"
#include "nautilus/simd/plugin.hpp"
#include "vector/InstEmitter.hpp"
#include "vector/VectorPasses.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <random>

#ifdef ENABLE_TBC_JIT
namespace nautilus::compiler::tbc::jit {
bool jitRuntimeAvailable(); // needs the stencils of Clang 19 and no ASan
} // namespace nautilus::compiler::tbc::jit
#endif

namespace nautilus::compiler {

namespace {

using nir::Op;
using nir::Ref;
using nir::TypeId;
using simd::InstEmitter;
using simd::Shape;
using simd::VOp;

constexpr TypeId ELEMS[] = {TypeId::I8, TypeId::I16, TypeId::I32, TypeId::I64, TypeId::F32, TypeId::F64};
constexpr uint32_t BUFFER = 2048;

/// The body of a function `(ptr a, ptr b, ptr out, i64 x) -> i64` that uses one operation, and the writer for it.
struct Body {
	InstEmitter& e;
	passes::MutableFunction& fn;
	Shape s;
	TypeId type;
	Ref a, b, out, x;
	uint32_t written = 0;

	uint32_t size() const {
		return nir::sizeOf(s.elem);
	}
	Ref vector(Ref base, uint32_t index) {
		return e.vop(VOp::Load, type, e.add(base, e.i64(int64_t(index) * s.bytes())));
	}
	Ref va(uint32_t index = 0) {
		return vector(a, index);
	}
	Ref vb(uint32_t index = 0) {
		return vector(b, index);
	}
	Ref compare(uint8_t flags, Ref l, Ref r) {
		return e.vop(VOp::Cmp, simd::maskOf(s.lanes), l, r, 0, flags);
	}
	/// A mask that depends on the input.
	Ref mask(uint32_t index = 1) {
		return compare(2, va(index), vb(index));
	}
	Ref next(uint32_t bytes) {
		const Ref to = e.add(out, e.i64(written));
		written += (bytes + 7) / 8 * 8;
		return to;
	}
	void keep(Ref v) {
		const auto t = e.typeOf(v);
		const auto shape = simd::shapeOf(t);
		if (!shape) {
			e.store(next(8), t == TypeId::Bool ? e.cast(v, TypeId::I64, 1) : v);
		} else if (shape->isMask()) {
			keep(e.vop(VOp::Select, type, v, va(), vb()));
		} else {
			e.vop(VOp::Store, TypeId::Void, next(shape->bytes()), v);
		}
	}
	/// The lanes of a mask and what is computed from them as a whole.
	void keepMask(Ref m) {
		keep(m);
		keep(e.vop(VOp::Count, TypeId::I64, m));
		keep(e.vop(VOp::Any, TypeId::Bool, m));
	}
};

struct Case {
	std::string name;
	std::function<void(Body&)> write;
};

std::vector<Case> casesFor(Shape s) {
	const bool isFloat = nir::isFloat(s.elem);
	const auto type = simd::typeOf(s.elem, s.lanes);
	const auto mask = simd::maskOf(s.lanes);
	std::vector<Case> cases;
	const auto add = [&](std::string name, std::function<void(Body&)> write) {
		cases.push_back({std::move(name), std::move(write)});
	};
	const auto binary = [&](const std::string& name, VOp op, uint8_t flags = 0) {
		add(name, [=](Body& f) { f.keep(f.e.vop(op, type, f.va(), f.vb(), 0, flags)); });
	};

	add("splat", [=](Body& f) { f.keep(f.e.vop(VOp::Splat, type, f.e.load(s.elem, f.a))); });
	add("splatConstants", [=](Body& f) {
		for (const double v : {0.0, 1.0, -3.0, 100.0}) {
			const uint64_t bits = s.elem == TypeId::F64   ? std::bit_cast<uint64_t>(v)
			                      : s.elem == TypeId::F32 ? std::bit_cast<uint32_t>(static_cast<float>(v))
			                                              : static_cast<uint64_t>(static_cast<int64_t>(v));
			f.keep(f.e.vop(VOp::Splat, type, f.e.constant(s.elem, bits)));
		}
	});
	add("splatMask", [=](Body& f) {
		f.keep(f.e.vop(VOp::Splat, mask, f.e.cmp(2, f.x, f.e.i64(0))));
		f.keep(f.e.vop(VOp::Splat, mask, f.e.cmp(5, f.x, f.e.i64(0))));
		for (const uint32_t v : {0, 1}) {
			const Ref m = f.e.vop(VOp::Splat, mask, f.e.constant(TypeId::Bool, v));
			f.keep(m);
			f.keep(f.e.vop(VOp::Count, TypeId::I64, m));
			f.keep(f.e.vop(VOp::Any, TypeId::Bool, m));
		}
	});
	binary("add", VOp::Add);
	binary("sub", VOp::Sub);
	binary("mul", VOp::Mul);
	binary("min", VOp::Min);
	binary("max", VOp::Max);
	add("shuffle", [=](Body& f) {
		const Ref v = f.va(), w = f.vb();
		const auto shuffled = [&](Ref l, Ref r, auto&& lane) {
			std::vector<uint32_t> list {s.lanes};
			for (uint32_t k = 0; k < s.lanes; ++k) {
				list.push_back(lane(k));
			}
			f.keep(f.e.raw(simd::opcodeOf(VOp::Shuffle), type, 0, l, r, 0, std::move(list)));
		};
		shuffled(v, w, [&](uint32_t k) { return s.lanes - 1 - k; });                    // of a only
		shuffled(v, w, [&](uint32_t k) { return s.lanes + k; });                        // b
		shuffled(v, w, [&](uint32_t k) { return k / 2 + (k % 2 != 0 ? s.lanes : 0); }); // interleaved
		shuffled(v, v, [&](uint32_t k) { return (k * 5 + 3) % (2 * s.lanes); });        // one vector twice
		shuffled(v, w, [&](uint32_t k) { return k + s.lanes / 2; });                    // across the seam
		shuffled(v, w, [&](uint32_t) { return 1u; });
	});
	if (!isFloat) {
		binary("minUnsigned", VOp::Min, 1);
		binary("maxUnsigned", VOp::Max, 1);
		add("masksAsIntegers", [=](Body& f) {
			// (the legalizer takes these back to masks, but for the ones that are stored)
			const Ref m = f.e.vop(VOp::Cast, type, f.mask(1)), n = f.e.vop(VOp::Cast, type, f.mask(2));
			const Ref zero = f.e.vop(VOp::Splat, type, f.e.constant(s.elem, 0));
			f.keep(m);
			const Ref both = f.e.vop(VOp::BAnd, type, m, n), either = f.e.vop(VOp::BOr, type, both, m);
			f.keepMask(f.compare(1, m, zero));
			f.keepMask(f.compare(1, f.e.vop(VOp::BXor, type, either, n), zero));
			f.keep(both);
			f.keepMask(f.compare(1, f.e.vop(VOp::BAnd, type, m, f.va()), zero)); // not a mask
		});
	}
	if (isFloat) {
		add("fma", [=](Body& f) {
			f.keep(f.e.vop(VOp::Fma, type, f.va(), f.vb(), f.va(2)));
			f.keep(f.e.vop(VOp::Fma, type, f.va(3), f.va(3), f.vb(2)));
		});
		for (uint8_t how = 0; how < 3; ++how) {
			add("reduce" + std::to_string(how), [=](Body& f) {
				const Ref r = f.e.vop(VOp::Reduce, s.elem, f.va(), 0, 0, how);
				f.keep(r);
				f.keep(f.e.op(Op::Add, s.elem, r, f.e.vop(VOp::Reduce, s.elem, f.vb(), 0, 0, how)));
			});
		}
		binary("div", VOp::Div);
		add("fneg", [=](Body& f) { f.keep(f.e.vop(VOp::FNeg, type, f.va())); });
	} else {
		binary("band", VOp::BAnd);
		binary("bor", VOp::BOr);
		binary("bxor", VOp::BXor);
		binary("shl", VOp::Shl);
		binary("shr", VOp::Shr);
		binary("shrUnsigned", VOp::Shr, 1);
		add("bnot", [=](Body& f) { f.keep(f.e.vop(VOp::BNot, type, f.va())); });
		add("step", [=](Body& f) {
			const Ref first = f.e.load(s.elem, f.a);
			for (const int32_t stride : {1, 3, -5, 1000}) {
				f.keep(f.e.vop(VOp::Step, type, first, static_cast<uint32_t>(stride)));
			}
			f.keep(f.e.vop(VOp::Step, type, f.e.constant(s.elem, 7), 2));
		});
		for (uint8_t how = 0; how < 5; ++how) {
			add("reduce" + std::to_string(how), [=](Body& f) {
				const Ref r = f.e.vop(VOp::Reduce, s.elem, f.va(), 0, 0, how);
				f.keep(r);
				f.keep(f.e.cmp(2, r, f.e.constant(s.elem, 5)));
			});
		}
	}
	for (uint8_t p = 0; p < 6; ++p) {
		add("cmp" + std::to_string(p), [=](Body& f) { f.keepMask(f.compare(p, f.va(), f.vb())); });
		if (!isFloat && p >= 2) {
			add("cmpUnsigned" + std::to_string(p), [=](Body& f) { f.keepMask(f.compare(p | 8, f.va(), f.vb())); });
		}
	}
	add("masks", [=](Body& f) {
		const Ref m = f.mask(1), n = f.mask(2);
		for (const auto op : {VOp::BAnd, VOp::BOr, VOp::BXor}) {
			f.keep(f.e.vop(op, mask, m, n));
		}
		const Ref no = f.e.vop(VOp::BNot, mask, m);
		f.keep(no);
		f.keep(f.e.vop(VOp::Count, TypeId::I64, no));
		f.keep(f.e.vop(VOp::Count, TypeId::I64, m));
		f.keep(f.e.vop(VOp::Any, TypeId::Bool, f.e.vop(VOp::BAnd, mask, m, n)));
		f.keep(f.e.vop(VOp::Any, TypeId::Bool, f.e.vop(VOp::BAnd, mask, m, no)));
	});
	add("load", [=](Body& f) {
		// (not at a multiple of anything)
		f.keep(f.e.vop(VOp::Load, type, f.e.add(f.a, f.e.i64(1))));
		f.keep(f.e.vop(VOp::LoadMasked, type, f.e.add(f.a, f.e.i64(3)), f.mask()));
	});
	add("storeMasked", [=](Body& f) {
		f.e.vop(VOp::StoreMasked, TypeId::Void, f.next(s.bytes()), f.va(), f.mask());
		f.e.vop(VOp::StoreMasked, TypeId::Void, f.next(s.bytes()), f.va(), f.mask(2));
	});
	add("storePacked", [=](Body& f) {
		const Ref m = f.mask();
		f.e.vop(VOp::StorePacked, TypeId::Void, f.next(s.bytes()), f.va(), m);
		f.e.vop(VOp::StorePacked, TypeId::Void, f.next(s.bytes()), f.vb(), m);
		f.keep(f.e.vop(VOp::Count, TypeId::I64, m));
		f.e.vop(VOp::StorePacked, TypeId::Void, f.next(s.bytes()), f.vb(), f.mask(2));
	});
	add("storePackedPadded", [=](Body& f) {
		// a padded store may write every lane: zeros over the lanes past the set ones make what it leaves exact
		const auto wide = nir::sizeOf(s.elem) == 8 ? TypeId::I64 : TypeId::I32;
		const auto positions = simd::typeOf(wide, s.lanes);
		const Ref zero = f.e.vop(VOp::Splat, type, f.e.constant(s.elem, 0));
		for (const Ref m : {f.mask(), f.mask(2), f.e.vop(VOp::Splat, mask, f.e.constant(TypeId::Bool, 1))}) {
			const Ref to = f.next(s.bytes());
			f.e.vop(VOp::StorePacked, TypeId::Void, to, f.va(), m, 1);
			Ref n = f.e.vop(VOp::Count, TypeId::I64, m);
			if (wide == TypeId::I32) {
				n = f.e.cast(n, TypeId::I32, static_cast<uint8_t>(nir::CastKind::Trunc));
			}
			const Ref past = f.e.vop(VOp::Cmp, mask, f.e.vop(VOp::Step, positions, f.e.constant(wide, 0), 1),
			                         f.e.vop(VOp::Splat, positions, n), 0, nir::CMP_GE);
			f.e.vop(VOp::StoreMasked, TypeId::Void, to, zero, past);
		}
	});
	if (const auto offsets = simd::typeOf(TypeId::I64, s.lanes); offsets != TypeId::Void) {
		const auto stepBack = static_cast<uint32_t>(-static_cast<int32_t>(nir::sizeOf(s.elem)) * 2);
		add("gather", [=](Body& f) {
			const Ref o = f.e.vop(VOp::Step, offsets, f.e.i64(300), stepBack);
			f.keep(f.e.vop(VOp::Gather, type, f.a, o, f.mask()));
			f.keep(f.e.vop(VOp::Gather, type, f.a, o, f.mask(2)));
		});
		for (uint8_t adds = 0; adds < 2; ++adds) {
			add(adds != 0 ? "scatterAdd" : "scatter", [=](Body& f) {
				// (all lanes to two places: the last one stays, or all of them are added)
				const Ref o = f.e.vop(VOp::BAnd, offsets, f.e.vop(VOp::Step, offsets, f.e.i64(64), stepBack),
				                      f.e.vop(VOp::Splat, offsets, f.e.i64(8)));
				f.e.raw(simd::opcodeOf(VOp::Scatter), TypeId::Void, adds, 0, 0, 0,
				        {4, f.next(16), o, f.va(), f.mask()});
			});
		}
	}
	add("gatherIndices", [=](Body& f) {
		const auto indices = simd::typeOf(TypeId::I32, s.lanes);
		const Ref up = f.e.vop(VOp::Step, indices, f.e.constant(TypeId::I32, 3), 2);
		const Ref down = f.e.vop(VOp::Step, indices, f.e.constant(TypeId::I32, 2), static_cast<uint32_t>(-1));
		const Ref middle = f.e.add(f.a, f.e.i64(256)); // (some indices are negative)
		f.keep(f.e.vop(VOp::Gather, type, f.a, up, f.mask()));
		f.keep(f.e.vop(VOp::Gather, type, middle, down, f.mask(2)));
		for (uint8_t adds = 0; adds < 2; ++adds) {
			const Ref to = f.e.add(f.next(256), f.e.i64(128));
			f.e.raw(simd::opcodeOf(VOp::Scatter), TypeId::Void, adds, 0, 0, 0, {4, to, down, f.va(), f.mask()});
			f.e.raw(simd::opcodeOf(VOp::Scatter), TypeId::Void, adds, 0, 0, 0,
			        {4, to, f.e.vop(VOp::Splat, indices, f.e.constant(TypeId::I32, 1)), f.vb(), f.mask(2)});
		}
	});
	add("lanes", [=](Body& f) {
		const Ref v = f.va(), m = f.mask();
		Ref w = f.vb();
		for (const uint32_t k : {0u, 1u, s.lanes / 2, s.lanes - 1}) {
			f.keep(f.e.vop(VOp::Extract, s.elem, v, k));
			f.keep(f.e.vop(VOp::Extract, TypeId::Bool, m, k));
			w = f.e.vop(VOp::Insert, type, w, f.e.load(s.elem, f.e.add(f.a, f.e.i64(k * 16))), k);
			f.keep(w);
		}
	});
	for (const auto to : ELEMS) {
		const auto wide = simd::typeOf(to, s.lanes);
		if (wide == TypeId::Void || to == s.elem) {
			continue;
		}
		const auto from = nir::sizeOf(s.elem), size = nir::sizeOf(to);
		std::vector<uint8_t> kinds;
		if (isFloat && nir::isFloat(to)) {
			kinds = {static_cast<uint8_t>(size > from ? 7 : 8)};
		} else if (isFloat) {
			kinds = {5, 6};
		} else if (nir::isFloat(to)) {
			kinds = {3, 4};
		} else {
			kinds = size > from ? std::vector<uint8_t> {0, 1} : std::vector<uint8_t> {2};
		}
		if (isFloat != nir::isFloat(to) && from == size) {
			kinds.push_back(9);
		}
		for (const uint8_t kind : kinds) {
			add("cast" + std::to_string(kind) + "to" + std::to_string(static_cast<int>(to)),
			    [=](Body& f) { f.keep(f.e.vop(VOp::Cast, wide, f.va(), 0, 0, kind)); });
		}
	}
	if (const auto wide = simd::typeOf(TypeId::I64, s.lanes);
	    !isFloat && nir::sizeOf(s.elem) < 8 && s.elem != TypeId::Bool && wide != TypeId::Void) {
		// (WebAssembly has an instruction for the product of two extended vectors)
		add("extendedMul", [=](Body& f) {
			const auto extend = [&](Ref v, uint8_t kind) {
				return f.e.vop(VOp::Cast, wide, v, 0, 0, kind);
			};
			const Ref a = f.va(), b = f.vb(), kept = extend(b, 0);
			for (const uint8_t kind : {0, 1}) {
				f.keep(f.e.vop(VOp::Mul, wide, extend(a, kind), extend(b, kind)));
				f.keep(f.e.vop(VOp::Mul, wide, extend(a, kind), kept)); // both signed, or only one
			}
			const Ref square = extend(a, 1);
			f.keep(f.e.vop(VOp::Mul, wide, square, square));
			f.keep(kept);
		});
	}
	add("pressure", [=](Body& f) {
		// more vectors and masks than registers
		std::vector<Ref> vectors, masks;
		for (uint32_t k = 0; k < 40; ++k) {
			vectors.push_back(f.e.vop(VOp::Load, type, f.e.add(f.a, f.e.i64(k * 5))));
			masks.push_back(f.compare(2, vectors.back(), f.vb()));
		}
		Ref v = f.vb();
		for (uint32_t k = 40; k-- > 0;) {
			v = f.e.vop(VOp::Select, type, masks[k], vectors[k], v);
			v = f.e.vop(VOp::Add, type, v, vectors[39 - k]);
		}
		f.keep(v);
	});
	add("loop", [=](Body& f) {
		// two vectors and two masks change places on the back edge, a scalar float lives next to them
		const Ref v0 = f.va(), w0 = f.vb(), m0 = f.mask(1), n0 = f.mask(2);
		auto& e = f.e;
		auto* const entry = e.at;
		const uint32_t loop = f.fn.freshBlockUid(), after = f.fn.freshBlockUid();
		std::vector<passes::MInst> body, last;
		e.at = &body;
		const Ref i = e.blockArg(TypeId::I64), v = e.blockArg(type), w = e.blockArg(type), m = e.blockArg(mask),
		          n = e.blockArg(mask), d = e.blockArg(TypeId::F64);
		const Ref i1 = e.add(i, e.i64(1)), d1 = e.op(Op::Add, TypeId::F64, d, e.load(TypeId::F64, f.a));
		const Ref u = e.vop(VOp::Select, type, m, v, w);
		e.condbr(e.cmp(2, i1, e.i64(5)), loop, {i1, w, u, n, m, d1}, after, {}, 0.8);
		e.at = &last;
		f.keep(u);
		f.keep(w);
		f.keep(n);
		e.vop(VOp::End, TypeId::Void, 0);
		f.keep(d1);
		e.op(Op::Ret, TypeId::Void, f.x);
		e.at = entry;
		e.br(loop, {e.i64(0), v0, w0, m0, n0, e.constant(TypeId::F64, 0)});
		f.fn.blocks.push_back({loop, 0, std::move(body)});
		f.fn.blocks.push_back({after, 0, std::move(last)});
	});
	return cases;
}

/// A module with a function per case.
nir::Module moduleOf(Shape s, const std::vector<Case>& cases) {
	std::string text = "nir 1.0\n";
	for (const auto& c : cases) {
		text += "\nfunc export @" + c.name +
		        " : (ptr, ptr, ptr, i64) -> i64 {\n^b0(%0: ptr, %1: ptr, %2: ptr, %3: i64):\n  ret %3\n}\n";
	}
	auto parsed = nir::parse(text);
	REQUIRE(parsed.ok());
	auto out = passes::copyForRewrite(*parsed.module);
	for (uint32_t k = 0; k < cases.size(); ++k) {
		auto fn = passes::decode(*parsed.module, k);
		InstEmitter e(out, fn);
		// the case is written to a list of its own, which ends in the `ret` it may replace
		std::vector<passes::MInst> insts = std::move(fn.blocks[0].insts);
		const auto ret = insts.back();
		insts.pop_back();
		e.at = &insts;
		Body body {e, fn, s, simd::typeOf(s.elem, s.lanes), insts[0].uid, insts[1].uid, insts[2].uid, insts[3].uid};
		cases[k].write(body);
		if (fn.blocks.size() == 1) {
			insts.push_back(ret);
		}
		REQUIRE(body.written <= BUFFER);
		fn.blocks[0].insts = std::move(insts);
		passes::encode(fn, out);
	}
	return out;
}

/// Values of type `t`: random ones, small ones and the ends of the range.
void fill(std::vector<uint8_t>& to, TypeId t, std::mt19937_64& random) {
	const uint32_t size = nir::sizeOf(t);
	for (size_t at = 0; at + size <= to.size(); at += size) {
		uint64_t bits = random();
		if (nir::isFloat(t)) {
			constexpr double INF = std::numeric_limits<double>::infinity();
			constexpr double SPECIAL[] = {0.0,  -0.0,   INF,      -INF,     std::numeric_limits<double>::quiet_NaN(),
			                              1e30, -1e30,  0x1p31,   -0x1p31,  0x1p32,
			                              -1.0, -0.999, 0x1p63,   -0x1p63,  0x1p64,
			                              1.5,  200.7,  -40000.2, 100000.5, 2147483647.5};
			const double v = bits % 3 == 0 ? SPECIAL[bits / 3 % std::size(SPECIAL)]
			                               : static_cast<double>(static_cast<int64_t>(bits) >> (bits % 48 + 8)) / 16;
			bits = t == TypeId::F64 ? std::bit_cast<uint64_t>(v) : std::bit_cast<uint32_t>(static_cast<float>(v));
		} else if (bits % 4 == 0) {
			constexpr uint64_t SPECIAL[] = {0,          1,          ~0ull,      0x7F,        0x80,
			                                0x7FFF,     0x8000,     0x7FFFFFFF, 0x80000000,  INT64_MAX,
			                                1ull << 63, 0xFFFFFFFF, 33,         0x100000000, 5};
			bits = SPECIAL[bits / 4 % std::size(SPECIAL)];
		} else if (bits % 4 == 1) {
			bits = (bits >> 8) % 16;
		}
		std::memcpy(to.data() + at, &bits, size);
	}
}

/// Whether the results agree; NaNs are not told apart, whatever the width of the floats.
bool same(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
	for (size_t at = 0; at < a.size(); at += 8) {
		uint64_t x = 0, y = 0;
		std::memcpy(&x, a.data() + at, 8);
		std::memcpy(&y, b.data() + at, 8);
		if (!testing::sameWord(x, y)) {
			return false;
		}
	}
	return true;
}

/// The inputs of a run and what the evaluator says that every case writes for them.
struct Expected {
	std::vector<uint8_t> a = std::vector<uint8_t>(BUFFER), b = std::vector<uint8_t>(BUFFER);
	uint64_t x = 0;
	std::vector<std::vector<uint8_t>> results;
};

/// The runs of a shape. They are the same for all backends, and the evaluator takes longer than the compiled code, so
/// those of the element type that is tested at the moment are kept.
const std::vector<Expected>& expectedFor(Shape s, const nir::Module& module, const std::vector<Case>& cases) {
	static TypeId kept = TypeId::Void;
	static std::map<uint32_t, std::vector<Expected>> byLanes;
	if (kept != s.elem) {
		byLanes.clear();
		kept = s.elem;
	}
	auto& runs = byLanes[s.lanes];
	if (runs.empty()) {
		std::mt19937_64 random(5);
		nir::test::Evaluator evaluator(module);
		for (int run = 0; run < 40; ++run) {
			auto& e = runs.emplace_back();
			fill(e.a, s.elem, random);
			fill(e.b, s.elem, random);
			e.x = random();
			for (const auto& c : cases) {
				auto& want = e.results.emplace_back(BUFFER, uint8_t {0x55});
				const std::vector<uint64_t> args {std::bit_cast<uint64_t>(e.a.data()),
				                                  std::bit_cast<uint64_t>(e.b.data()),
				                                  std::bit_cast<uint64_t>(want.data()), e.x};
				evaluator.call(c.name, args);
			}
		}
	}
	return runs;
}

void check(Shape s, const std::string& name, const std::string& isa) {
	const bool jit = name == "tbc-jit";
#ifdef ENABLE_TBC_JIT
	if (jit && !tbc::jit::jitRuntimeAvailable()) {
		return;
	}
#else
	if (jit) {
		return;
	}
#endif
	const std::string backendName = jit ? "tbc" : name;
	const auto* backend = nirbackend::NirBackendRegistry::instance().find(backendName);
	if (backend == nullptr) {
		return;
	}
	const auto cases = casesFor(s);
	const auto original = moduleOf(s, cases);
	{
		const auto problems = nir::verify(original);
		INFO((problems.empty() ? "" : problems[0].message));
		REQUIRE(problems.empty());
	}
	engine::Options options;
	options.setOption("simd.isa", isa);
	options.setOption("tbc.mode", std::string(jit ? "jit" : "interp"));
	passes::PassContext passContext {options};
	auto module = std::make_shared<nir::Module>(original);
	const auto legalize = simd::makeLegalizeVectorsPass(simd::vectorTargetOf(backendName, options));
	if (auto changed = legalize->run(original, passContext)) {
		const auto problems = nir::verify(*changed);
		INFO((problems.empty() ? "" : problems[0].message));
		REQUIRE(problems.empty());
		module = std::make_shared<nir::Module>(std::move(*changed));
	}
	module->rebuildIndexes();
	const DumpHandler dumps(options, "vectorops");
	CompilationStatistics statistics;
	const nirbackend::HostEnvironment host;
	const nirbackend::CompileContext context {dumps, options, &statistics, nullptr, host};
	const auto code = backend->compile(module, context);
	REQUIRE(code != nullptr);

	const auto& runs = expectedFor(s, original, cases);
	for (size_t k = 0; k < cases.size(); ++k) {
		auto f = code->getInvocableMember<uint64_t, uint64_t, uint64_t, uint64_t, uint64_t>(cases[k].name);
		for (size_t run = 0; run < runs.size(); ++run) {
			const auto& e = runs[run];
			std::vector<uint8_t> got(BUFFER, 0x55);
			INFO(cases[k].name << " run " << run);
			const uint64_t result = f(std::bit_cast<uint64_t>(e.a.data()), std::bit_cast<uint64_t>(e.b.data()),
			                          std::bit_cast<uint64_t>(got.data()), e.x);
			REQUIRE(result == e.x);
			REQUIRE(same(e.results[k], got));
		}
	}
}

} // namespace

TEST_CASE("every vector operation on every backend") {
	for (const auto elem : ELEMS) {
		for (const std::string backend : {"tbc", "tbc-jit", "asmjit", "mlir", "cpp", "wasm"}) {
			for (const std::string isa : {"auto", "avx2", "scalar", "calls"}) {
				const bool tbc = backend.starts_with("tbc");
				if ((backend == "cpp" && isa != "auto") || (backend == "wasm" && isa == "avx2") ||
				    (tbc && isa == "avx2") || (!tbc && isa == "calls")) {
					continue; // the same as "auto"
				}
				DYNAMIC_SECTION(backend << " " << isa << " of type " << static_cast<int>(elem)) {
					for (const uint32_t lanes : {2, 4, 8, 16}) {
						if (simd::typeOf(elem, lanes) != TypeId::Void) {
							INFO("lanes " << lanes);
							check({elem, lanes}, backend, isa);
						}
					}
				}
			}
		}
	}
}

} // namespace nautilus::compiler
