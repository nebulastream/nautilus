#include "codegen/DeviceBuiltins.hpp"
#include <algorithm>
#include <array>
#include <unordered_map>

namespace nautilus::gpu::codegen {

namespace {

struct Builtin {
	const char* cuda;
	const char* metal;
};

const std::unordered_map<std::string_view, Builtin>& builtins() {
	// Metal has no `double`, so the f64 functions have no Metal form. The Metal functions are the precise ones, because
	// the library is compiled without fast math.
#define MATH1(name, metal)                                                                                             \
	{"std." #name "_f32", {#name "f($0)", metal "($0)"}}, {                                                            \
		"std." #name "_f64", {                                                                                         \
			#name "($0)", nullptr                                                                                      \
		}                                                                                                              \
	}
#define MATH2(name)                                                                                                    \
	{"std." #name "_f32", {#name "f($0, $1)", #name "($0, $1)"}}, {                                                    \
		"std." #name "_f64", {                                                                                         \
			#name "($0, $1)", nullptr                                                                                  \
		}                                                                                                              \
	}
#define ROUND(name, cuda, metal)                                                                                       \
	{"std." #name "_f32", {"u64(" cuda "f($0))", "u64(i64(" metal "($0)))"}}, {                                        \
		"std." #name "_f64", {                                                                                         \
			"u64(" cuda "($0))", nullptr                                                                               \
		}                                                                                                              \
	}
#define BITS(name, helper)                                                                                             \
	{"std." name "_u8", {helper, helper}}, {"std." name "_u16", {helper, helper}},                                     \
	    {"std." name "_u32", {helper, helper}}, {                                                                      \
		"std." name "_u64", {                                                                                          \
			helper, helper                                                                                             \
		}                                                                                                              \
	}
	static const std::unordered_map<std::string_view, Builtin> table = {
	    MATH1(fabs, "fabs"),
	    MATH1(sin, "sin"),
	    MATH1(cos, "cos"),
	    MATH1(tan, "tan"),
	    MATH1(asin, "asin"),
	    MATH1(acos, "acos"),
	    MATH1(atan, "atan"),
	    MATH1(sinh, "sinh"),
	    MATH1(cosh, "cosh"),
	    MATH1(tanh, "tanh"),
	    MATH1(exp, "exp"),
	    MATH1(exp2, "exp2"),
	    MATH1(log, "log"),
	    MATH1(log2, "log2"),
	    MATH1(log10, "log10"),
	    MATH1(sqrt, "sqrt"),
	    MATH1(ceil, "ceil"),
	    MATH1(floor, "floor"),
	    MATH1(trunc, "trunc"),
	    MATH1(round, "round"),
	    MATH1(rint, "rint"),
	    MATH1(nearbyint, "rint"),
	    MATH2(atan2),
	    MATH2(pow),
	    MATH2(copysign),
	    {"std.fma_f32", {"fmaf($0, $1, $2)", "fma($0, $1, $2)"}},
	    {"std.fma_f64", {"fma($0, $1, $2)", nullptr}},
	    ROUND(lround, "llround", "round"),
	    ROUND(llround, "llround", "round"),
	    ROUND(lrint, "llrint", "rint"),
	    ROUND(llrint, "llrint", "rint"),
	    {"std.abs_i32", {"naut_abs($0)", "naut_abs($0)"}},
	    {"std.abs_i64", {"naut_abs($0)", "naut_abs($0)"}},
	    BITS("countl_zero", "naut_clz($0)"),
	    BITS("countr_zero", "naut_ctz($0)"),
	    BITS("popcount", "naut_popcount($0)"),
	    BITS("rotl", "naut_rotl($0, $1)"),
	    BITS("rotr", "naut_rotr($0, $1)"),
	    {"std.byteswap_u16", {"naut_byteswap($0)", "naut_byteswap($0)"}},
	    {"std.byteswap_u32", {"naut_byteswap($0)", "naut_byteswap($0)"}},
	    {"std.byteswap_u64", {"naut_byteswap($0)", "naut_byteswap($0)"}},
	    {"core.memcpy", {"naut_memcpy($0, $1, $2)", "naut_memcpy($0, $1, $2)"}},
	    {"core.memmove", {"naut_memmove($0, $1, $2)", "naut_memmove($0, $1, $2)"}},
	    {"core.memset", {"naut_memset($0, $1, $2)", "naut_memset($0, $1, $2)"}},
	    {"core.memcmp", {"naut_memcmp($0, $1, $2)", "naut_memcmp($0, $1, $2)"}},
	};
#undef MATH1
#undef MATH2
#undef ROUND
#undef BITS
	return table;
}

struct Helper {
	std::string_view name;
	std::string_view cuda;
	std::string_view metal; ///< the same text as for CUDA when empty
};

// `NAUT_FN` is the qualifier of a function in the dialect. Pointers are template parameters, because MSL has a pointer
// type per address space.
constexpr Helper HELPERS[] = {
    {"naut_abs",
     R"(template <typename T>
NAUT_FN T naut_abs(T x) {
	return (x >> (sizeof(T) * 8 - 1)) != 0 ? T(0) - x : x;
}
)",
     {}},
    {"naut_clz",
     R"(NAUT_FN u32 naut_clz(u32 x) { return __clz(x); }
NAUT_FN u32 naut_clz(u64 x) { return __clzll(x); }
NAUT_FN u32 naut_clz(u16 x) { return __clz(u32(x)) - 16u; }
NAUT_FN u32 naut_clz(u8 x) { return __clz(u32(x)) - 24u; }
)",
     R"(template <typename T>
NAUT_FN u32 naut_clz(T x) { return u32(clz(x)); }
)"},
    {"naut_ctz",
     R"(NAUT_FN u32 naut_ctz(u64 x) { return x == 0 ? 64u : u32(__ffsll(x)) - 1u; }
NAUT_FN u32 naut_ctz(u32 x) { return x == 0 ? 32u : u32(__ffs(x)) - 1u; }
NAUT_FN u32 naut_ctz(u16 x) { return x == 0 ? 16u : u32(__ffs(x)) - 1u; }
NAUT_FN u32 naut_ctz(u8 x) { return x == 0 ? 8u : u32(__ffs(x)) - 1u; }
)",
     R"(template <typename T>
NAUT_FN u32 naut_ctz(T x) { return u32(ctz(x)); }
)"},
    {"naut_popcount",
     R"(NAUT_FN u32 naut_popcount(u64 x) { return __popcll(x); }
NAUT_FN u32 naut_popcount(u32 x) { return __popc(x); }
NAUT_FN u32 naut_popcount(u16 x) { return __popc(x); }
NAUT_FN u32 naut_popcount(u8 x) { return __popc(x); }
)",
     R"(template <typename T>
NAUT_FN u32 naut_popcount(T x) { return u32(popcount(x)); }
)"},
    {"naut_rotl",
     R"(template <typename T>
NAUT_FN T naut_rotl(T x, u32 n) {
	const u32 width = sizeof(T) * 8;
	n &= width - 1u;
	return n == 0u ? x : T(T(x << n) | T(x >> (width - n)));
}
)",
     {}},
    {"naut_rotr",
     R"(template <typename T>
NAUT_FN T naut_rotr(T x, u32 n) {
	const u32 width = sizeof(T) * 8;
	n &= width - 1u;
	return n == 0u ? x : T(T(x >> n) | T(x << (width - n)));
}
)",
     {}},
    {"naut_byteswap",
     R"(template <typename T>
NAUT_FN T naut_byteswap(T x) {
	T result = 0;
	for (u32 i = 0; i < sizeof(T); ++i) {
		result = T(T(result << 8) | T(T(x >> (8 * i)) & T(0xff)));
	}
	return result;
}
)",
     {}},
    // saturating, and 0 for a NaN: the bounds are powers of two, which both floating-point types represent exactly
    {"naut_f2i",
     R"(template <typename T, typename F>
NAUT_FN T naut_f2i(F x, F low, F high, T minimum, T maximum) {
	return x != x ? T(0) : x <= low ? minimum : x >= high ? maximum : T(x);
}
)",
     {}},
    {"naut_bitcast",
     R"(template <typename To, typename From>
NAUT_FN To naut_bitcast(From x) {
	To result;
	memcpy(&result, &x, sizeof(To));
	return result;
}
)",
     R"(template <typename To, typename From>
NAUT_FN To naut_bitcast(From x) {
	return as_type<To>(x);
}
)"},
    {"naut_load_bytes",
     R"(template <typename T, typename P>
NAUT_FN T naut_load_bytes(P p) {
	T result = 0;
	for (u32 i = 0; i < sizeof(T); ++i) {
		result = T(result | T(T(p[i]) << (8 * i)));
	}
	return result;
}
)",
     {}},
    {"naut_store_bytes",
     R"(template <typename T, typename P>
NAUT_FN void naut_store_bytes(P p, T x) {
	for (u32 i = 0; i < sizeof(T); ++i) {
		p[i] = u8(x >> (8 * i));
	}
}
)",
     {}},
    {"naut_memcpy",
     R"(NAUT_FN u8* naut_memcpy(u8* to, const u8* from, u64 n) {
	memcpy(to, from, n);
	return to;
}
)",
     R"(template <typename P, typename Q>
NAUT_FN P naut_memcpy(P to, Q from, u64 n) {
	for (u64 i = 0; i < n; ++i) {
		to[i] = from[i];
	}
	return to;
}
)"},
    {"naut_memmove",
     R"(NAUT_FN u8* naut_memmove(u8* to, const u8* from, u64 n) {
	if (to <= from) {
		for (u64 i = 0; i < n; ++i) {
			to[i] = from[i];
		}
	} else {
		for (u64 i = n; i > 0; --i) {
			to[i - 1] = from[i - 1];
		}
	}
	return to;
}
)",
     R"(template <typename P, typename Q>
NAUT_FN P naut_memmove(P to, Q from, u64 n) {
	for (u64 i = 0; i < n; ++i) {
		to[i] = from[i];
	}
	return to;
}
template <typename P>
NAUT_FN P naut_memmove(P to, P from, u64 n) {
	if (to <= from) {
		for (u64 i = 0; i < n; ++i) {
			to[i] = from[i];
		}
	} else {
		for (u64 i = n; i > 0; --i) {
			to[i - 1] = from[i - 1];
		}
	}
	return to;
}
)"},
    {"naut_memset",
     R"(template <typename P>
NAUT_FN P naut_memset(P to, u32 value, u64 n) {
	for (u64 i = 0; i < n; ++i) {
		to[i] = u8(value);
	}
	return to;
}
)",
     {}},
    {"naut_memcmp",
     R"(template <typename P, typename Q>
NAUT_FN u32 naut_memcmp(P a, Q b, u64 n) {
	for (u64 i = 0; i < n; ++i) {
		if (a[i] != b[i]) {
			return u32(i32(a[i]) - i32(b[i]));
		}
	}
	return 0;
}
)",
     {}},
    {"naut_lane",
     R"(NAUT_FN u32 naut_lane() {
	u32 lane;
	asm("mov.u32 %0, %%laneid;" : "=r"(lane));
	return lane;
}
)",
     R"()"},
    // MSL has the weak exchange only; it may fail although the values are equal
    {"naut_atomic_cas", R"()",
     R"(template <typename P>
NAUT_FN u32 naut_atomic_cas(P p, u32 expected, u32 desired) {
	u32 old = expected;
	while (!atomic_compare_exchange_weak_explicit(p, &old, desired, memory_order_relaxed, memory_order_relaxed)) {
		if (old != expected) {
			return old;
		}
	}
	return expected;
}
)"},
    // threadgroup memory has no floating-point atomics before MSL 4.1
    {"naut_atomic_add_float", R"()",
     R"(NAUT_FN float naut_atomic_add_float(threadgroup u8* p, float value) {
	threadgroup atomic_uint* word = (threadgroup atomic_uint*)p;
	u32 old = atomic_load_explicit(word, memory_order_relaxed);
	while (!atomic_compare_exchange_weak_explicit(word, &old, as_type<u32>(as_type<float>(old) + value),
	                                              memory_order_relaxed, memory_order_relaxed)) {
	}
	return as_type<float>(old);
}
NAUT_FN float naut_atomic_add_float(device u8* p, float value) {
	return atomic_fetch_add_explicit((device atomic_float*)p, value, memory_order_relaxed);
}
)"},
};

constexpr std::array<std::string_view, 6> HOST_OPERATIONS = {"gpu.launch",      "gpu.launch_async", "gpu.host_buffer",
                                                             "gpu.synchronize", "gpu.set_grid",     "gpu.set_block"};

} // namespace

const char* builtinExpression(std::string_view intrinsic, Dialect dialect) {
	const auto it = builtins().find(intrinsic);
	if (it == builtins().end()) {
		return nullptr;
	}
	return dialect == Dialect::Cuda ? it->second.cuda : it->second.metal;
}

bool isLaunch(std::string_view intrinsic) {
	return intrinsic == "gpu.launch" || intrinsic == "gpu.launch_async";
}

bool isHostOperation(std::string_view intrinsic) {
	return std::find(HOST_OPERATIONS.begin(), HOST_OPERATIONS.end(), intrinsic) != HOST_OPERATIONS.end();
}

bool isDeviceFunction(std::string_view intrinsic) {
	return builtins().contains(intrinsic) || (intrinsic.starts_with("gpu.") && !isHostOperation(intrinsic));
}

bool interleavesThreads(std::string_view intrinsic) {
	return intrinsic == "gpu.sync_threads" || intrinsic == "gpu.shared_alloca" ||
	       intrinsic.starts_with("gpu.warp_shuffle") || intrinsic == "gpu.warp_any" || intrinsic == "gpu.warp_all" ||
	       intrinsic == "gpu.warp_ballot";
}

std::string_view helperDefinition(std::string_view name, Dialect dialect) {
	for (const auto& helper : HELPERS) {
		if (helper.name == name) {
			return dialect == Dialect::Metal && !helper.metal.empty() ? helper.metal : helper.cuda;
		}
	}
	return {};
}

} // namespace nautilus::gpu::codegen
