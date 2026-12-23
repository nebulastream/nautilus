#pragma once

// Loops over columns for the tests of the vectorizer: NIR with names for values, random inputs, and a comparison of all
// memory and the result. The evaluator checks the pass in nir-tests (VectorizeTest.cpp), every backend is checked in
// execution-tests (VectorizeBackendTest.cpp).

#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <vector>

namespace nautilus::testing {

/// Replaces the names of values (`%key`) by their position in the function, which is how the text form names them, and
/// numbers the blocks in the order they are written in.
inline std::string numbered(const std::string& text) {
	std::istringstream in(text);
	std::vector<std::string> lines;
	for (std::string line; std::getline(in, line);) {
		lines.push_back(line);
	}
	const auto nameAt = [](const std::string& s, size_t at) {
		size_t end = at + 1;
		while (end < s.size() && (std::isalnum(static_cast<unsigned char>(s[end])) != 0 || s[end] == '_')) {
			++end;
		}
		return s.substr(at + 1, end - at - 1);
	};
	std::string out;
	for (size_t i = 0; i < lines.size(); ++i) {
		if (lines[i].rfind("func ", 0) != 0) {
			out += lines[i] + "\n";
			continue;
		}
		size_t end = i;
		while (lines[end] != "}") {
			++end;
		}
		std::map<std::string, uint32_t> position, blocks;
		uint32_t next = 0;
		for (size_t l = i + 1; l < end; ++l) {
			const auto& s = lines[l];
			if (s.rfind("^", 0) == 0) {
				blocks.emplace(nameAt(s, 0), static_cast<uint32_t>(blocks.size()));
				for (size_t p = s.find('%'); p != std::string::npos; p = s.find('%', p + 1)) {
					position[nameAt(s, p)] = next++;
				}
			} else if (s.find_first_not_of(" ") != std::string::npos && s.rfind("  alloca ", 0) != 0) {
				if (s.rfind("  %", 0) == 0) {
					position[nameAt(s, 2)] = next;
				}
				++next;
			}
		}
		for (; i <= end; ++i) {
			std::string s;
			for (size_t c = 0; c < lines[i].size(); ++c) {
				if (lines[i][c] == '%') {
					const auto name = nameAt(lines[i], c);
					s += "%" + std::to_string(position.at(name));
					c += name.size();
				} else if (lines[i][c] == '^') {
					const auto name = nameAt(lines[i], c);
					s += "^b" + std::to_string(blocks.at(name));
					c += name.size();
				} else {
					s += lines[i][c];
				}
			}
			out += s + "\n";
		}
		--i;
	}
	return out;
}

/// What a kernel gets for a parameter.
enum class Arg : uint8_t {
	Rows,     ///< the number of rows
	Bound,    ///< a value to compare with
	F64Bound, ///< the same as a double
	I64,      ///< a column of small signed numbers
	I32,
	I16,
	I8,
	Bool,
	F64, ///< a column of doubles, NaN, infinities and both zeros among them
	F32,
	Index,   ///< u32 row numbers of other columns
	Pointer, ///< a column of pointers into the memory of the kernel
	Groups,  ///< u32 numbers of 16 groups
	Out,     ///< memory that is written
	Cell,    ///< one i64
	PtrCell, ///< a pointer to a pointer to an i64 column
};

struct VectorKernel {
	const char* name;
	std::vector<Arg> args;
	/// What the pass reports: a part of its note.
	const char* note;
	/// Vectorized only with the promise that ranges do not overlap, and the inputs keep it.
	bool noOverlap = false;
	/// Whether the pass vectorizes the loop.
	bool vectorized = true;
	std::string body;
};

/// The memory and the arguments of one call. Every argument has its own range of `memory`, or with `overlap` one that
/// starts somewhere in the range of another; only columns that name addresses are never written.
struct KernelInput {
	static constexpr size_t ROWS = 80, STRIDE = 1280, SLOTS = 12;
	std::vector<uint64_t> memory;
	std::vector<uint64_t> args;

	static bool namesAddresses(Arg a) {
		return a == Arg::Index || a == Arg::Pointer || a == Arg::Groups || a == Arg::PtrCell;
	}

	KernelInput(const VectorKernel& kernel, std::mt19937_64& random, bool overlap) {
		memory.assign(STRIDE * SLOTS / 8, 0);
		for (auto& word : memory) {
			word = random() % 200;
		}
		const int64_t rows =
		    random() % 8 == 0 ? -static_cast<int64_t>(random() % 20) : static_cast<int64_t>(random() % 70);
		auto* const base = reinterpret_cast<std::byte*>(memory.data());
		size_t slot = 0;
		const auto number = [&] {
			return static_cast<int64_t>(random() % 200) - 100;
		};
		const auto real = [&]() -> double {
			switch (random() % 24) {
			case 0:
				return -0.0;
			case 1:
				return 0.0;
			case 2:
				return std::numeric_limits<double>::infinity();
			case 3:
				return std::numeric_limits<double>::quiet_NaN();
			default:
				return static_cast<double>(number()) / 7.0;
			}
		};
		for (const Arg arg : kernel.args) {
			if (arg == Arg::Rows) {
				args.push_back(static_cast<uint64_t>(rows));
				continue;
			}
			if (arg == Arg::Bound) {
				args.push_back(static_cast<uint64_t>(number()));
				continue;
			}
			if (arg == Arg::F64Bound) {
				const double v = static_cast<double>(number()) / 7.0;
				args.push_back(0);
				std::memcpy(&args.back(), &v, 8);
				continue;
			}
			size_t offset = STRIDE * slot++;
			if (overlap && !namesAddresses(arg) && random() % 2 == 0) {
				const size_t other = random() % ((SLOTS - 1) * STRIDE / 8) * 8;
				bool free = true;
				size_t at = 0;
				for (const Arg a : kernel.args) {
					if (a != Arg::Rows && a != Arg::Bound && a != Arg::F64Bound) {
						free &= !namesAddresses(a) || other + STRIDE <= at || at + STRIDE <= other;
						at += STRIDE;
					}
				}
				offset = free ? other : offset;
			}
			auto* const p = base + offset;
			const auto fill = [&](auto make) {
				using T = decltype(make());
				for (size_t i = 0; i < ROWS; ++i) {
					const T v = make();
					std::memcpy(p + i * sizeof(T), &v, sizeof(T));
				}
			};
			switch (arg) {
			case Arg::I64:
				fill([&] { return number(); });
				break;
			case Arg::I32:
				fill([&] { return static_cast<int32_t>(number()); });
				break;
			case Arg::I16:
				fill([&] { return static_cast<int16_t>(number()); });
				break;
			case Arg::I8:
				fill([&] { return static_cast<int8_t>(number()); });
				break;
			case Arg::Bool:
				fill([&] { return static_cast<uint8_t>(random() % 2); });
				break;
			case Arg::F64:
				fill([&] { return real(); });
				break;
			case Arg::F32:
				fill([&] { return static_cast<float>(real()); });
				break;
			case Arg::Index:
				fill([&] { return static_cast<uint32_t>(random() % ROWS); });
				break;
			case Arg::Groups:
				fill([&] { return static_cast<uint32_t>(random() % 16); });
				break;
			case Arg::Pointer:
				fill([&] { return reinterpret_cast<uint64_t>(base + random() % 512 * 8); });
				break;
			case Arg::PtrCell: {
				const auto column = reinterpret_cast<uint64_t>(base + random() % 512 * 8);
				std::memcpy(p, &column, 8);
				break;
			}
			default:
				break;
			}
			args.push_back(reinterpret_cast<uint64_t>(p));
		}
	}
};

/// Whether two values are equal or both NaN: which NaN an operation gives is the CPU's and the compiler's choice.
inline bool sameWord(uint64_t a, uint64_t b) {
	const auto half = [](uint64_t v, int shift) {
		return std::bit_cast<float>(static_cast<uint32_t>(v >> shift));
	};
	const auto sameHalf = [&](int shift) {
		return static_cast<uint32_t>(a >> shift) == static_cast<uint32_t>(b >> shift) ||
		       (std::isnan(half(a, shift)) && std::isnan(half(b, shift)));
	};
	return a == b || (std::isnan(std::bit_cast<double>(a)) && std::isnan(std::bit_cast<double>(b))) ||
	       (sameHalf(0) && sameHalf(32));
}

/// A pure function of the host that the kernels call.
inline uint64_t mixBits(uint64_t a, uint64_t b) noexcept {
	const uint64_t x = (a ^ b) * 0x9E3779B97F4A7C15ull;
	return x ^ (x >> 29);
}

inline const std::vector<VectorKernel>& vectorKernels() {
	static const std::vector<VectorKernel> kernels = [] {
		using enum Arg;
		std::vector<VectorKernel> all;
		// the shape of most kernels: ^head(%i, state) / ^body ... / `next` ends the row with the new state
		const auto loop = [](const std::string& params, const std::string& result, const std::string& states,
		                     const std::string& init, const std::string& row, const std::string& next,
		                     const std::string& ret, const std::string& tables = "") {
			return "nir 1.0\n" + tables + "\nfunc export @kernel : (" + params.substr(params.find('|') + 1) + ") -> " +
			       result + " {\n^b0(" + params.substr(0, params.find('|')) + "):\n  br ^b1(0:i64" + init +
			       ")\n^b1(%i: i64" + states + "):\n  %more = cmp.lt.s %i, %n\n  condbr %more, ^b2, ^b9\n^b2:\n" + row +
			       "  %nexti = add %i, 1:i64\n  br ^b1(%nexti" + next + ")\n^b9:\n  ret" + ret + "\n}\n";
		};
		const std::string P = ": ptr";
		all.push_back({"selection",
		               {I64, Out, Rows, Bound},
		               "filter, append",
		               false,
		               true,
		               loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		                    R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%k)
^b3:
  %ko = mul %k, 8:i64
  %kp = add %out, %ko
  store %kp, %i
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
)",
		                    ", %k2", " %k")});
		all.push_back({"selectionU32",
		               {I32, Out, Rows, Bound},
		               "filter, append",
		               false,
		               true,
		               loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 5:i64",
		                    R"(  %c32 = cast.trunc %c : i32
  %o = mul %i, 4:i64
  %p = add %a, %o
  %v = load %p : i32
  %t = cmp.ge.s %v, %c32
  condbr %t, ^b3, ^b4(%k)
^b3:
  %ko = mul %k, 4:i64
  %kp = add %out, %ko
  %id = cast.trunc %i : i32
  store %kp, %id
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
)",
		                    ", %k2", " %k")});
		all.push_back({"branchlessAppend",
		               {I64, I32, Out, Rows, Bound},
		               "append",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, ptr, i64, i64", "i64", ", %k: i64",
		                    ", 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %o4 = mul %i, 4:i64
  %q = add %b, %o4
  %w = load %q : i32
  %t = cmp.lt.s %v, %c
  %ko = mul %k, 4:i64
  %kp = add %out, %ko
  store %kp, %w
  %one = cast.zext %t : i64
  %k2 = add %k, %one
)",
		                    ", %k2", " %k")});
		all.push_back({"pointerCursor",
		               {I16, Out, Rows, Bound},
		               "append",
		               false,
		               true,
		               loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: ptr", ", %out",
		                    R"(  %c16 = cast.trunc %c : i16
  %o = mul %i, 2:i64
  %p = add %a, %o
  %v = load %p : i16
  %t = cmp.gt.s %v, %c16
  condbr %t, ^b3, ^b4(%k)
^b3:
  store %k, %v
  %k1 = add %k, 2:i64
  br ^b4(%k1)
^b4(%k2: ptr):
)",
		                    ", %k2", " %n")});
		all.push_back({"twoAppends",
		               {I64, F64, F32, Out, Out, Out, Rows, Bound},
		               "append",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %d: ptr, %o1: ptr, %o2: ptr, %o3: ptr, %n: i64, %c: i64|"
		                    "ptr, ptr, ptr, ptr, ptr, ptr, i64, i64",
		                    "i64", ", %k: i64, %l: i64", ", 0:i64, 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4
^b3:
  %q = add %b, %o
  %w = load %q : f64
  %ko = mul %k, 8:i64
  %kp = add %o1, %ko
  store %kp, %w
  %x = mul %v, 3:i64
  %kp2 = add %o2, %ko
  store %kp2, %x
  %k1 = add %k, 1:i64
  br ^b5(%k1, %l)
^b4:
  %o4 = mul %i, 4:i64
  %r = add %d, %o4
  %y = load %r : f32
  %lo = mul %l, 4:i64
  %lp = add %o3, %lo
  store %lp, %y
  %l1 = add %l, 1:i64
  br ^b5(%k, %l1)
^b5(%k2: i64, %l2: i64):
)",
		                    ", %k2, %l2", " %k")});
		all.push_back({"project",
		               {F64, F64, Out, Rows},
		               "rows per step",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %out: ptr, %n: i64|ptr, ptr, ptr, i64", "i64", "", "",
		                    R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : f64
  %q = add %b, %o
  %w = load %q : f64
  %x = sub 1.0:f64, %w
  %y = mul %v, %x
  %z = fneg %y
  %u = div %z, %v
  %r = add %out, %o
  store %r, %u
)",
		                    "", " %n")});
		all.push_back({"inPlace",
		               {I64, Rows, Bound},
		               "rows per step",
		               false,
		               true,
		               loop("%a: ptr, %n: i64, %c: i64|ptr, i64, i64", "i64", "", "", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.ne %v, %c
  condbr %t, ^b3, ^b4
^b3:
  %x = mul %v, %c
  store %p, %x
  br ^b4
^b4:
)",
		                    "", " %n")});
		all.push_back({"filteredDoubleSum",
		               {F64, F64, Rows, F64Bound},
		               "ordered float sum",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %n: i64, %c: f64|ptr, ptr, i64, f64", "f64", ", %s: f64", ", -0.0:f64",
		                    R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : f64
  %t = cmp.lt %v, %c
  condbr %t, ^b3, ^b4(%s)
^b3:
  %q = add %b, %o
  %w = load %q : f64
  %s1 = add %s, %w
  br ^b4(%s1)
^b4(%s2: f64):
)",
		                    ", %s2", " %s")});
		all.push_back({"predicatedDoubleSums",
		               {F64, F64, I64, Rows, F64Bound},
		               "ordered float sum",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %d: ptr, %n: i64, %c: f64|ptr, ptr, ptr, i64, f64", "f64",
		                    ", %s: f64, %r: f64, %m: i64", ", 0.0:f64, 0.0:f64, 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : f64
  %t = cmp.ge %v, %c
  %q = add %b, %o
  %w = load %q : f64
  %x = select %t, %w, 0.0:f64
  %s1 = add %s, %x
  %y = mul %w, %v
  %r1 = sub %r, %y
  %e = add %d, %o
  %f = load %e : i64
  %g = select %t, %f, 0:i64
  %m1 = add %m, %g
)",
		                    ", %s1, %r1, %m1", " %s")});
		all.push_back({"integerSums",
		               {I64, I32, I8, Rows, Bound},
		               "filter",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %d: ptr, %n: i64, %c: i64|ptr, ptr, ptr, i64, i64", "i64",
		                    ", %s: i64, %q: i32, %k: i64", ", 7:i64, 0:i32, 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %o4 = mul %i, 4:i64
  %p4 = add %b, %o4
  %w = load %p4 : i32
  %p1 = add %d, %i
  %x = load %p1 : i8
  %y = cast.sext %x : i64
  %t = cmp.lt.s %v, %c
  %u = cmp.gt.u %y, 50:i64
  %tu = and %t, %u
  condbr %tu, ^b3, ^b4(%s, %q)
^b3:
  %z = mul %y, %v
  %s1 = sub %s, %z
  %q1 = add %q, %w
  br ^b4(%s1, %q1)
^b4(%s2: i64, %q2: i32):
  %nt = not %t
  %one = select %nt, 1:i64, 0:i64
  %k1 = add %k, %one
  %s3 = add %s2, %y
)",
		                    ", %s3, %q2, %k1", " %s")});
		all.push_back({"minimumAndMaximum",
		               {I64, I32, Rows, Bound},
		               "filter",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %lo: i64, %hi: i32",
		                    ", 9223372036854775807:i64, -2147483648:i32", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %o4 = mul %i, 4:i64
  %p4 = add %b, %o4
  %w = load %p4 : i32
  %t = cmp.lt.s %v, %lo
  %lo1 = select %t, %v, %lo
  %f = cmp.ne %v, %c
  condbr %f, ^b3, ^b6(%hi)
^b3:
  %u = cmp.gt.s %w, %hi
  condbr %u, ^b4, ^b5
^b4:
  br ^b7(%w)
^b5:
  br ^b7(%hi)
^b7(%hi1: i32):
  br ^b6(%hi1)
^b6(%hi2: i32):
)",
		                    ", %lo1, %hi2", " %lo")});
		all.push_back({"dictionary",
		               {Index, F64, Out, Rows},
		               "gather",
		               true,
		               true,
		               loop("%a: ptr, %b: ptr, %out: ptr, %n: i64|ptr, ptr, ptr, i64", "i64", "", "",
		                    R"(  %o = mul %i, 4:i64
  %p = add %a, %o
  %v = load %p : i32
  %w = cast.zext %v : i64
  %x = mul %w, 8:i64
  %q = add %b, %x
  %y = load %q : f64
  %o8 = mul %i, 8:i64
  %r = add %out, %o8
  store %r, %y
)",
		                    "", " %n")});
		all.push_back({"selectionVector",
		               {Index, I64, I64, Out, Rows, Bound},
		               "conflict checks",
		               false,
		               true,
		               loop("%sel: ptr, %a: ptr, %m: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, ptr, ptr, i64, i64",
		                    "i64", ", %k: i64", ", 0:i64", R"(  %o = mul %i, 4:i64
  %p = add %sel, %o
  %v = load %p : i32
  %w = cast.zext %v : i64
  %wd = shr.u %w, 6:i64
  %wo = shl %wd, 3:i64
  %mp = add %m, %wo
  %bits = load %mp : i64
  %b = shr.u %bits, %w
  %b1 = band %b, 1:i64
  %null = cmp.eq %b1, 0:i64
  condbr %null, ^b4(%k), ^b3
^b3:
  %x = mul %w, 8:i64
  %q = add %a, %x
  %y = load %q : i64
  %t = cmp.lt.s %y, %c
  condbr %t, ^b5, ^b4(%k)
^b5:
  %ko = mul %k, 4:i64
  %kp = add %out, %ko
  store %kp, %v
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
)",
		                    ", %k2", " %k")});
		all.push_back({"chasedPointers",
		               {Pointer, Out, Rows, Bound},
		               "conflict checks",
		               false,
		               true,
		               loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %s: i64", ", 0:i64",
		                    R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %q = load %p : ptr
  %q8 = add %q, 8:i64
  %v = load %q8 : i64
  %w = load %q : i64
  %x = bxor %v, %w
  %t = cmp.lt.s %x, %c
  condbr %t, ^b3, ^b4(%s)
^b3:
  %r = add %out, %o
  store %r, %x
  %s1 = add %s, %x
  br ^b4(%s1)
^b4(%s2: i64):
)",
		                    ", %s2", " %s")});
		all.push_back({"reloadedColumn",
		               {PtrCell, Out, Rows, Cell},
		               "rows per step",
		               false,
		               true,
		               loop("%cell: ptr, %out: ptr, %n: i64, %k: ptr|ptr, ptr, i64, ptr", "i64", "", "",
		                    R"(  %a = load %cell : ptr
  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %x = load %k : i64
  %y = add %v, %x
  %t = cmp.gt.s %y, 0:i64
  condbr %t, ^b3, ^b4
^b3:
  %z = load %k : i64
  %z1 = mul %z, %y
  %r = add %out, %o
  store %r, %z1
  br ^b4
^b4:
)",
		                    "", " %n")});
		all.push_back({"narrowColumns",
		               {I8, I16, Bool, Out, Out, Rows, Bound},
		               "filter",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %f: ptr, %o1: ptr, %o2: ptr, %n: i64, %c: i64|"
		                    "ptr, ptr, ptr, ptr, ptr, i64, i64",
		                    "i64", "", "", R"(  %p = add %a, %i
  %v = load %p : i8
  %o = shl %i, 1:i64
  %q = add %b, %o
  %w = load %q : i16
  %vw = cast.sext %v : i16
  %x = mul %vw, %w
  %fp = add %f, %i
  %g = load %fp : bool
  condbr %g, ^b3, ^b4(%w)
^b3:
  %y = shr.s %x, 3:i16
  %v2 = add %v, %v
  %r = add %o1, %i
  store %r, %v2
  br ^b4(%y)
^b4(%z: i16):
  %lt = cmp.lt.u %z, %w
  %ne = cmp.ne %lt, %g
  %r2 = add %o2, %i
  store %r2, %ne
)",
		                    "", " %n")});
		all.push_back({"casts",
		               {I32, F32, F64, Out, Out, Out, Rows},
		               "rows per step",
		               false,
		               true,
		               loop("%a: ptr, %b: ptr, %d: ptr, %o1: ptr, %o2: ptr, %o3: ptr, %n: i64|"
		                    "ptr, ptr, ptr, ptr, ptr, ptr, i64",
		                    "i64", "", "", R"(  %o4 = mul %i, 4:i64
  %o8 = mul %i, 8:i64
  %p = add %a, %o4
  %v = load %p : i32
  %q = add %b, %o4
  %w = load %q : f32
  %r = add %d, %o8
  %x = load %r : f64
  %vf = cast.sitofp %v : f64
  %vu = cast.uitofp %v : f64
  %wd = cast.fpext %w : f64
  %s0 = add %vf, %wd
  %s1 = mul %s0, %vu
  %t1 = add %o1, %o8
  store %t1, %s1
  %xi = cast.fptosi %x : i64
  %xu = cast.fptoui %x : i32
  %xs = cast.zext %xu : i64
  %xx = add %xi, %xs
  %xb = cast.bitcast %x : i64
  %xy = bxor %xx, %xb
  %t2 = add %o2, %o8
  store %t2, %xy
  %wi = cast.fptosi %w : i32
  %ws = cast.sitofp %wi : f32
  %xt = cast.fptrunc %x : f32
  %wt = add %ws, %xt
  %t3 = add %o3, %o4
  store %t3, %wt
)",
		                    "", " %n")});
		all.push_back({"rowLayout",
		               {I64, Out, Rows, Bound},
		               "append",
		               false,
		               true,
		               loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		                    R"(  %o = mul %i, 16:i64
  %p = add %a, %o
  %q = add %p, 8:i64
  %v = load %q : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%k)
^b3:
  %w = load %p : i64
  %ko = mul %k, 8:i64
  %kp = add %out, %ko
  store %kp, %w
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
)",
		                    ", %k2", " %k")});
		all.push_back(
		    {"hashed",
		     {I64, I64, Out, Rows},
		     "calls per row",
		     false,
		     true,
		     loop("%a: ptr, %b: ptr, %out: ptr, %n: i64|ptr, ptr, ptr, i64", "i64", ", %last: i64", ", 3:i64",
		          R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %q = add %b, %o
  %w = load %q : i64
  %h = call #c0(%v, %w)
  %h2 = call #c0(%h, 17:i64)
  %d = rem.s %h2, 1000:i64
  %r = add %out, %o
  store %r, %d
)",
		          ", %d", " %last",
		          "pointer #p0 = callee local MIX\ncallee #c0 = external #p0 : (i64, i64) -> i64 attrs(noArgRead, "
		          "noArgWrite, noOtherRead, noOtherWrite, noUnwind, willReturn)\n")});
		all.push_back({"counter32", {I32, Out, Bound, Rows}, "append", false, true, R"(nir 1.0

func export @kernel : (ptr, ptr, i64, i64) -> i64 {
^b0(%a: ptr, %out: ptr, %c: i64, %n64: i64):
  %n = cast.trunc %n64 : i32
  %c32 = cast.trunc %c : i32
  br ^b1(2:i32, 0:i64)
^b1(%i: i32, %k: i64):
  %more = cmp.ge.s %i, %n
  condbr %more, ^b9, ^b2
^b2:
  %w = cast.sext %i : i64
  %o = mul %w, 4:i64
  %p = add %a, %o
  %v = load %p : i32
  %t = cmp.ne %v, %c32
  condbr %t, ^b3, ^b4(%k)
^b3:
  %ko = mul %k, 4:i64
  %kp = add %out, %ko
  store %kp, %i
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
  %i1 = add %i, 1:i32
  br ^b1(%i1, %k2)
^b9:
  %ii = cast.sext %i : i64
  %r = add %ii, %k
  ret %r
}
)"});
		all.push_back({"nested", {I64, I64, Out, Rows, Bound}, "append", false, true, R"(nir 1.0

func export @kernel : (ptr, ptr, ptr, i64, i64) -> i64 {
^b0(%a: ptr, %b: ptr, %out: ptr, %rows: i64, %c: i64):
  %n = band %rows, 63:i64
  br ^b1(0:i64, 0:i64)
^b1(%j: i64, %k: i64):
  %mj = cmp.lt.s %j, 2:i64
  condbr %mj, ^b2(%j, %k, %a), ^b9
^b2(%i: i64, %l: i64, %p: ptr):
  %mi = cmp.lt.u %i, %n
  condbr %mi, ^b3, ^b7
^b3:
  %v = load %p : i64
  %t = cmp.gt.s %v, %c
  condbr %t, ^b4, ^b5(%l)
^b4:
  %lo = mul %l, 8:i64
  %lp = add %out, %lo
  store %lp, %v
  %l1 = add %l, 1:i64
  br ^b5(%l1)
^b5(%l2: i64):
  %i1 = add %i, 1:i64
  %p1 = add %p, 8:i64
  br ^b2(%i1, %l2, %p1)
^b7:
  %j1 = add %j, 1:i64
  br ^b1(%j1, %l)
^b9:
  ret %k
}
)"});
		all.push_back({"groupUpdates",
		               {Groups, I64, F64, Out, Rows, Bound},
		               "group update",
		               true,
		               true,
		               loop("%g: ptr, %a: ptr, %b: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, ptr, ptr, i64, i64",
		                    "i64", "", "", R"(  %o = mul %i, 4:i64
  %p = add %g, %o
  %v = load %p : i32
  %w = cast.zext %v : i64
  %x = mul %w, 24:i64
  %q = add %out, %x
  %o8 = mul %i, 8:i64
  %ap = add %a, %o8
  %y = load %ap : i64
  %t = cmp.lt.s %y, %c
  condbr %t, ^b3, ^b4
^b3:
  %s = load %q : i64
  %s1 = add %s, %y
  store %q, %s1
  %q8 = add %q, 8:i64
  %bp = add %b, %o8
  %z = load %bp : f64
  %f = load %q8 : f64
  %f1 = add %f, %z
  store %q8, %f1
  %q16 = add %q, 16:i64
  store %q16, %y
  br ^b4
^b4:
)",
		                    "", " %n")});
		// loops the pass leaves alone, and why
		all.push_back({"plainDoubleSum",
		               {F64, Rows},
		               "only adds floats",
		               false,
		               false,
		               loop("%a: ptr, %n: i64|ptr, i64", "f64", ", %s: f64", ", 0.0:f64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : f64
  %s1 = add %s, %v
)",
		                    ", %s1", " %s")});
		all.push_back({"prefixSum",
		               {I64, Out, Rows},
		               "running state",
		               false,
		               false,
		               loop("%a: ptr, %out: ptr, %n: i64|ptr, ptr, i64", "i64", ", %s: i64", ", 0:i64",
		                    R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %s1 = add %s, %v
  %q = add %out, %o
  store %q, %s1
)",
		                    ", %s1", " %s")});
		all.push_back({"groupsWithoutPromise",
		               {Groups, Out, Rows},
		               "computed addresses",
		               false,
		               false,
		               loop("%g: ptr, %out: ptr, %n: i64|ptr, ptr, i64", "i64", "", "", R"(  %o = mul %i, 4:i64
  %p = add %g, %o
  %v = load %p : i32
  %w = cast.zext %v : i64
  %x = mul %w, 8:i64
  %q = add %out, %x
  %s = load %q : i64
  %s1 = add %s, 1:i64
  store %q, %s1
)",
		                    "", " %n")});
		return all;
	}();
	return kernels;
}

} // namespace nautilus::testing
