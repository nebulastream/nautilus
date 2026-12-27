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
				// (now and then no row or every row is on one side of it)
				args.push_back(static_cast<uint64_t>(random() % 6 != 0 ? number() : random() % 2 != 0 ? 101 : -101));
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

/// A random loop over three columns: calculations of every type, filters inside filters, stores to the row's place of
/// one column, appends to another, and sums. The pass need not vectorize it.
class RandomKernel {
public:
	explicit RandomKernel(uint64_t seed) : random_(seed) {
	}

	VectorKernel make() {
		static constexpr std::array ARGS = {Arg::I8, Arg::I16, Arg::I32, Arg::I64, Arg::F32, Arg::F64};
		VectorKernel kernel {"random", {}, "", false, true, ""};
		floatSum_ = below(3) == 0;
		std::string params;
		for (int c = 0; c < 3; ++c) {
			columns_[c] = below(ARGS.size());
			kernel.args.push_back(ARGS[columns_[c]]);
			params += "%c" + std::to_string(c) + ": ptr, ";
		}
		for (const auto a : {Arg::Out, Arg::Out, Arg::Rows, Arg::Bound}) {
			kernel.args.push_back(a);
		}
		stored_ = below(TYPES.size());
		appended_ = below(TYPES.size());
		values_ = {{"%i", I64}, {"%c", I64}};
		const auto row = statements(1, {"%k", "%s", "%d"}, final_);
		kernel.body =
		    "nir 1.0\n\nfunc export @kernel : (ptr, ptr, ptr, ptr, ptr, i64, i64) -> " +
		    std::string(floatSum_ ? "f64" : "i64") + " {\n^b0(" + params +
		    "%stores: ptr, %appends: ptr, %n: i64, %c: i64):\n  br ^head(0:i64, 0:i64, 0:i64, 0.0:f64)\n"
		    "^head(%i: i64, %k: i64, %s: i64, %d: f64):\n  %more = cmp.lt.s %i, %n\n"
		    "  condbr %more, ^row, ^end\n^row:\n" +
		    row + "  %nexti = add %i, 1:i64\n  br ^head(%nexti, " + final_[0] + ", " + final_[1] + ", " + final_[2] +
		    ")\n^end:\n" +
		    (floatSum_ ? "  ret %d\n}\n" : "  %both = mul %k, 1000003:i64\n  %r = add %both, %s\n  ret %r\n}\n");
		return kernel;
	}

private:
	static constexpr std::array<const char*, 6> TYPES = {"i8", "i16", "i32", "i64", "f32", "f64"};
	static constexpr std::array<int, 6> SIZES = {1, 2, 4, 8, 4, 8};
	static constexpr size_t I64 = 3, F32 = 4, F64 = 5;
	/// The names of the append position, the integer sum and the float sum at some point of the row.
	using State = std::array<std::string, 3>;
	struct Value {
		std::string name;
		size_t type;
	};

	std::mt19937_64 random_;
	std::vector<Value> values_;
	std::array<size_t, 3> columns_ {};
	size_t stored_ = 0, appended_ = 0;
	bool floatSum_ = false;
	State final_;
	int names_ = 0;

	size_t below(size_t n) {
		return static_cast<size_t>(random_() % n);
	}
	std::string fresh(const char* prefix) {
		return prefix + std::to_string(names_++);
	}
	static bool isFloat(size_t type) {
		return type >= F32;
	}
	std::string define(std::string& out, size_t type, const std::string& what) {
		const auto name = fresh("%v");
		out += "  " + name + " = " + what + "\n";
		values_.push_back({name, type});
		return name;
	}
	std::string literal(size_t type) {
		const auto n = static_cast<int>(below(21)) - 10;
		return std::to_string(n) + (isFloat(type) ? ".5:" : ":") + TYPES[type];
	}

	/// A value of the type: one that exists, a constant, or a conversion of another.
	std::string any(std::string& out, size_t type) {
		std::vector<std::string> fitting;
		for (const auto& v : values_) {
			if (v.type == type) {
				fitting.push_back(v.name);
			}
		}
		if (!fitting.empty() && below(4) != 0) {
			return fitting[below(fitting.size())];
		}
		if (below(4) == 0) {
			return literal(type);
		}
		const auto from = values_[below(values_.size())];
		if (from.type == type) {
			return from.name;
		}
		std::string cast;
		if (isFloat(type)) {
			cast = isFloat(from.type) ? (type == F64 ? "fpext" : "fptrunc") : below(3) != 0 ? "sitofp" : "uitofp";
		} else if (isFloat(from.type)) {
			cast = below(3) != 0 ? "fptosi" : "fptoui";
		} else {
			cast = SIZES[type] < SIZES[from.type] ? "trunc" : below(2) != 0 ? "sext" : "zext";
		}
		return define(out, type, "cast." + cast + " " + from.name + " : " + TYPES[type]);
	}

	std::string condition(std::string& out, int depth = 0) {
		const auto name = fresh("%t");
		if (depth < 2 && below(4) == 0) {
			const auto a = condition(out, depth + 1), b = condition(out, depth + 1);
			static constexpr std::array OPS = {"and", "or"};
			out += "  " + name + " = " + OPS[below(2)] + " " + a + ", " + b + "\n";
			return name;
		}
		const auto type = values_[below(values_.size())].type;
		const auto a = any(out, type), b = any(out, type);
		static constexpr std::array KINDS = {"eq", "ne", "lt", "le", "gt", "ge"};
		const auto kind = below(KINDS.size());
		const std::string sign = isFloat(type) || kind < 2 ? "" : below(2) != 0 ? ".s" : ".u";
		out += "  " + name + " = cmp." + KINDS[kind] + sign + " " + a + ", " + b + "\n";
		return name;
	}

	void calculate(std::string& out) {
		const auto type = values_[below(values_.size())].type;
		const auto a = any(out, type);
		switch (below(8)) {
		case 0: {
			const auto t = condition(out);
			const auto b = any(out, type);
			define(out, type, "select " + t + ", " + a + ", " + b);
			return;
		}
		case 1:
			define(out, type, (isFloat(type) ? "fneg " : "bnot ") + a);
			return;
		case 2:
			if (!isFloat(type)) {
				static constexpr std::array OPS = {"shl", "shr.s", "shr.u"};
				const auto by = std::to_string(below(8 * SIZES[type])) + ":" + TYPES[type];
				define(out, type, std::string(OPS[below(3)]) + " " + a + ", " + by);
				return;
			}
			[[fallthrough]];
		default: {
			static constexpr std::array FLOAT = {"add", "sub", "mul", "div"};
			static constexpr std::array INT = {"add", "sub", "mul", "band", "bor", "bxor"};
			const auto b = any(out, type);
			define(out, type,
			       std::string(isFloat(type) ? FLOAT[below(FLOAT.size())] : INT[below(INT.size())]) + " " + a + ", " +
			           b);
		}
		}
	}

	std::string place(std::string& out, const std::string& base, const std::string& index, size_t type) {
		const auto offset = fresh("%o"), address = fresh("%p");
		out += "  " + offset + " = mul " + index + ", " + std::to_string(SIZES[type]) + ":i64\n";
		out += "  " + address + " = add " + base + ", " + offset + "\n";
		return address;
	}

	/// Some statements, and in `after` the state behind them.
	std::string statements(int depth, State state, State& after) {
		std::string out;
		for (auto count = 2 + below(4); count > 0; --count) {
			switch (below(9)) {
			case 0:
			case 1:
			case 2: {
				const auto c = below(3);
				const auto address = place(out, "%c" + std::to_string(c), "%i", columns_[c]);
				define(out, columns_[c], "load " + address + " : " + TYPES[columns_[c]]);
				break;
			}
			case 3: {
				const auto value = any(out, stored_);
				out += "  store " + place(out, "%stores", "%i", stored_) + ", " + value + "\n";
				break;
			}
			case 4: {
				const auto value = any(out, appended_);
				const auto next = fresh("%k");
				const auto address = place(out, "%appends", state[0], appended_);
				out += "  store " + address + ", " + value + "\n  " + next + " = add " + state[0] + ", 1:i64\n";
				state[0] = next;
				break;
			}
			case 5: {
				const size_t which = floatSum_ ? 2 : 1;
				const auto value = any(out, floatSum_ ? F64 : I64);
				const auto next = fresh("%s");
				out += "  " + next + " = add " + state[which] + ", " + value + "\n";
				state[which] = next;
				break;
			}
			case 6:
				if (depth <= 3) {
					out += filter(depth, state);
					break;
				}
				[[fallthrough]];
			default:
				calculate(out);
				break;
			}
		}
		after = state;
		return out;
	}

	/// `if (t) { ... } else { ... }`, the second part empty as often as not.
	std::string filter(int depth, State& state) {
		std::string out;
		const auto t = condition(out);
		const auto id = std::to_string(names_++);
		const auto outer = values_.size();
		State yes, no = state;
		const auto taken = statements(depth + 1, state, yes);
		values_.resize(outer);
		const bool hasElse = below(2) == 0;
		const auto other = hasElse ? statements(depth + 1, state, no) : std::string();
		values_.resize(outer);
		const auto arguments = [](const State& s) {
			return "(" + s[0] + ", " + s[1] + ", " + s[2] + ")";
		};
		out += "  condbr " + t + ", ^yes" + id + ", " + (hasElse ? "^no" + id : "^join" + id + arguments(state)) + "\n";
		out += "^yes" + id + ":\n" + taken + "  br ^join" + id + arguments(yes) + "\n";
		if (hasElse) {
			out += "^no" + id + ":\n" + other + "  br ^join" + id + arguments(no) + "\n";
		}
		state = {"%k_" + id, "%s_" + id, "%d_" + id};
		out += "^join" + id + "(" + state[0] + ": i64, " + state[1] + ": i64, " + state[2] + ": f64):\n";
		return out;
	}
};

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
		// branches on constants: exits that are never taken, and one side of an `if`
		all.push_back({"constantBranches",
		               {I64, Out, Rows, Bound},
		               "filter, append",
		               false,
		               true,
		               loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		                    R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  condbr false:bool, ^b9, ^b3
^b3:
  condbr true:bool, ^b5(%v), ^b4
^b4:
  %u = mul %v, 7:i64
  condbr true:bool, ^b5(%u), ^b9
^b5(%w: i64):
  %t = cmp.lt.s %w, %c
  condbr %t, ^b6, ^b7(%k)
^b6:
  %ko = mul %k, 8:i64
  %kp = add %out, %ko
  store %kp, %w
  %k1 = add %k, 1:i64
  br ^b7(%k1)
^b7(%k2: i64):
)",
		                    ", %k2", " %k")});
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
		// (a second write to the group of a row, which would come after the first writes of all rows)
		all.push_back({"groupsWrittenTwice",
		               {Groups, I64, F64, Out, Rows, Bound},
		               "writes to its group more than once",
		               true,
		               false,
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
  store %q, %y
  %s = load %q : i64
  %s1 = add %s, 1:i64
  store %q, %s1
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
		// ---- addresses that take a detour, and other forms of the same thing
		const auto add = [&](const char* name, std::vector<Arg> args, const char* note, bool vectorized,
		                     std::string body, bool noOverlap = false) {
			all.push_back({name, std::move(args), note, noOverlap, vectorized, std::move(body)});
		};
		add("backwards", {I64, Out, Rows, Bound}, "overlap checks", true,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", "", "",
		         R"(  %back = mul %i, -8:i64
  %p = add %a, %back
  %q = add %p, 640:i64
  %v = load %q : i64
  %o = mul %i, 8:i64
  %r = add %out, %o
  %x = bxor %v, %c
  store %r, %x
)",
		         "", " %n"));
		add("integerAddresses", {I64, Out, Rows, Bound}, "append", true,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		         R"(  %ai = cast.ptrtoint %a : i64
  %o = shl %i, 3:i64
  %pi = add %ai, %o
  %p = cast.inttoptr %pi : ptr
  %p8i = cast.ptrtoint %p : i64
  %p8j = add 8:i64, %p8i
  %p8 = cast.inttoptr %p8j : ptr
  %v = load %p8 : i64
  %t = cmp.gt.s %v, %c
  condbr %t, ^b3, ^b4(%k)
^b3:
  %ko = shl %k, 3:i64
  %kp = add %out, %ko
  store %kp, %v
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
)",
		         ", %k2", " %k"));
		add("integerCursor", {I32, Out, Rows, Bound}, "append", true, R"(nir 1.0

func export @kernel : (ptr, ptr, i64, i64) -> i64 {
^b0(%a: ptr, %out: ptr, %n: i64, %c: i64):
  %c32 = cast.trunc %c : i32
  %first = cast.ptrtoint %out : i64
  br ^b1(0:i64, %first)
^b1(%i: i64, %k: i64):
  %more = cmp.lt.s %i, %n
  condbr %more, ^b2, ^b9
^b2:
  %o = mul %i, 4:i64
  %p = add %a, %o
  %v = load %p : i32
  %t = cmp.lt.s %v, %c32
  condbr %t, ^b3, ^b4(%k)
^b3:
  %kp = cast.inttoptr %k : ptr
  store %kp, %v
  %k1 = add %k, 4:i64
  br ^b4(%k1)
^b4(%k2: i64):
  %i1 = add %i, 1:i64
  br ^b1(%i1, %k2)
^b9:
  %r = sub %k, %first
  ret %r
}
)");
		// a pointer for each row: as an address through an integer, as a value, and the one of the last row
		// (the pointers lead to the first four columns, two of which only keep the others out of there)
		add("pointerValues", {Pointer, I64, I64, I64, Out, Out, Rows}, "gather", true,
		    loop("%a: ptr, %b: ptr, %c1: ptr, %c2: ptr, %o1: ptr, %o2: ptr, %n: i64|ptr, ptr, ptr, ptr, ptr, ptr, i64",
		         "i64", ", %last: ptr", ", %a",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %q = load %p : ptr
  %qi = cast.ptrtoint %q : i64
  %qj = add %qi, 16:i64
  %q16 = cast.inttoptr %qj : ptr
  %v = load %q16 : i64
  %bp = add %b, %o
  %w = load %bp : i64
  %inside = add %b, %w
  %diff = cast.ptrtoint %inside : i64
  %bi = cast.ptrtoint %b : i64
  %d = sub %diff, %bi
  %x = add %v, %d
  %r = add %o1, %o
  store %r, %x
  %above = cmp.gt %q, %b
  %flag = cast.zext %above : i64
  %r2 = add %o2, %o
  store %r2, %flag
)",
		         ", %q", " %n"),
		    true);
		// ---- operations on bools, casts and divisions
		add("boolsAsValues", {I64, I64, Out, Out, Rows, Bound}, "filter", true,
		    loop("%a: ptr, %b: ptr, %o1: ptr, %o2: ptr, %n: i64, %c: i64|ptr, ptr, ptr, ptr, i64, i64", "i64",
		         ", %k: i64", ", 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %q = add %b, %o
  %w = load %q : i64
  %t = cmp.lt.s %v, %c
  %u = cmp.lt.s %w, 0:i64
  %low = band %v, 1:i64
  %odd = cmp.ne %low, 0:i64
  %either = select %t, %u, %odd
  condbr %t, ^b3, ^b4(%u)
^b3:
  %both = cmp.eq %u, %odd
  br ^b4(%both)
^b4(%g: bool):
  %r = add %o1, %i
  store %r, %g
  %r2 = add %o2, %i
  store %r2, %either
  %one8 = cast.zext %g : i8
  %one = cast.zext %one8 : i64
  %k1 = add %k, %one
)",
		         ", %k1", " %k"));
		add("divisions", {F64, I64, I32, Out, Out, Out, Rows, F64Bound}, "calls per row", true,
		    loop("%a: ptr, %b: ptr, %d: ptr, %o1: ptr, %o2: ptr, %o3: ptr, %n: i64, %c: f64|"
		         "ptr, ptr, ptr, ptr, ptr, ptr, i64, f64",
		         "i64", "", "", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : f64
  %x = rem %v, %c
  %r = add %o1, %o
  store %r, %x
  %q = add %b, %o
  %w = load %q : i64
  %y = div.s %w, 7:i64
  %r2 = add %o2, %o
  store %r2, %y
  %o4 = mul %i, 4:i64
  %s = add %d, %o4
  %z = load %s : i32
  %z1 = div.u %z, 10:i32
  %z2 = rem.u %z, 10:i32
  %z3 = sub %z1, %z2
  %r3 = add %o3, %o4
  store %r3, %z3
)",
		         "", " %n"));
		add("callsUnderAFilter", {I64, Pointer, Out, Rows, Bound}, "calls per row", true,
		    loop("%a: ptr, %b: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, ptr, i64, i64", "i64", ", %s: i64", ", 0:i64",
		         R"(  %seed = call #c0(%c, 17:i64)
  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%s)
^b3:
  %h = call #c0(%v, %seed)
  %q = add %b, %o
  %w = load %q : ptr
  %x = call #c1(%w, %h)
  %y = cast.ptrtoint %x : i64
  %r = add %out, %o
  store %r, %y
  %s1 = add %s, %h
  br ^b4(%s1)
^b4(%s2: i64):
)",
		         ", %s2", " %s",
		         "pointer #p0 = callee local MIX\ncallee #c0 = external #p0 : (i64, i64) -> i64 attrs(noArgRead, "
		         "noArgWrite, noOtherRead, noOtherWrite, noUnwind, willReturn)\ncallee #c1 = external #p0 : (ptr, "
		         "i64) -> ptr attrs(noArgRead, noArgWrite, noOtherRead, noOtherWrite, noUnwind, willReturn)\n"));
		// ---- states
		add("minimumWithCompany", {I64, I64, Rows, Bound}, "rows per step", true,
		    loop("%a: ptr, %b: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64",
		         ", %lo: i64, %hi: i64, %s: i64, %u: i64", ", 9223372036854775807:i64, 0:i64, 0:i64, 1:i64",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %q = add %b, %o
  %w = load %q : i64
  %t = cmp.lt.s %v, %lo
  condbr %t, ^b3(%v, %lo, %c), ^b3(%lo, %lo, %c)
^b3(%lo1: i64, %old: i64, %same: i64):
  %x = cmp.gt.u %hi, %w
  %hi1 = select %x, %hi, %w
  %s1 = add %s, %same
)",
		         ", %lo1, %hi1, %s1, %c", " %lo"));
		add("dictionaryBehindAFilter", {Index, I64, F64, Out, Rows, Bound}, "conflict checks", true,
		    loop("%x: ptr, %a: ptr, %b: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, ptr, ptr, i64, i64", "i64",
		         ", %k: i64", ", 0:i64", R"(  %o8 = mul %i, 8:i64
  %ap = add %a, %o8
  %v = load %ap : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%k)
^b3:
  %o = mul %i, 4:i64
  %p = add %x, %o
  %y = load %p : i32
  %w = cast.zext %y : i64
  %z = mul %w, 8:i64
  %q = add %b, %z
  %f = load %q : f64
  %ko = mul %k, 8:i64
  %kp = add %out, %ko
  store %kp, %f
  %k1 = add %k, 1:i64
  br ^b4(%k1)
^b4(%k2: i64):
)",
		         ", %k2", " %k"));
		// ---- columns of one memory, whose distance follows from how their addresses are computed
		add("knownDistances", {I64, Rows, Bound}, "rows per step", true,
		    loop("%a: ptr, %n: i64, %c: i64|ptr, i64, i64", "i64", "", "", R"(  %u = band %c, 7:i64
  %o = mul %i, 8:i64
  %u8 = shl %u, 3:i64
  %twice = add %u8, %u8
  %ai = cast.ptrtoint %a : i64
  %bi = add %ai, %twice
  %b = cast.inttoptr %bi : ptr
  %p = add %b, %o
  %p1 = add %p, 16:i64
  %v = load %p1 : i64
  %u2 = mul %u, 2:i64
  %j = add %i, %u2
  %jo = mul %j, 8:i64
  %q = add %a, %jo
  %q2 = add %q, 24:i64
  %q1 = sub %q2, 16:i64
  %w = mul %v, 3:i64
  store %q1, %w
)",
		         "", " %n"));
		add("previousRow", {I64, Rows, Bound}, "a row depends on one that the same step does", false,
		    loop("%a: ptr, %n: i64, %c: i64|ptr, i64, i64", "i64", "", "", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %q = add %p, 8:i64
  %w = add %v, %c
  store %q, %w
)",
		         "", " %n"));
		add("storesInTurn", {I64, Out, Rows}, "a row depends on one that the same step does", false,
		    loop("%a: ptr, %out: ptr, %n: i64|ptr, ptr, i64", "i64", "", "", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %q = add %out, %o
  store %q, %v
  %q1 = add %q, 8:i64
  store %q1, %i
)",
		         "", " %n"));
		// ---- loops the pass leaves alone
		add("movingBound", {I64, Rows}, "the number of rows changes in the loop", false, R"(nir 1.0

func export @kernel : (ptr, i64) -> i64 {
^b0(%a: ptr, %n: i64):
  br ^b1(0:i64, %n, 0:i64)
^b1(%i: i64, %m: i64, %s: i64):
  %more = cmp.lt.s %i, %m
  condbr %more, ^b2, ^b9
^b2:
  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.gt.s %v, 50:i64
  %less = cast.zext %t : i64
  %m1 = sub %m, %less
  %s1 = add %s, %v
  %i1 = add %i, 1:i64
  br ^b1(%i1, %m1, %s1)
^b9:
  ret %s
}
)");
		add("cycleWithTwoEntries", {I64, Rows, Bound}, "a cycle with two entries", false,
		    loop("%a: ptr, %n: i64, %c: i64|ptr, i64, i64", "i64", ", %s: i64", ", 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3(%v), ^b4(%v)
^b3(%x: i64):
  %x1 = shr.s %x, 1:i64
  %big = cmp.gt.s %x1, 9:i64
  condbr %big, ^b4(%x1), ^b5(%x1)
^b4(%y: i64):
  %y1 = sub %y, 7:i64
  %big2 = cmp.gt.s %y1, 9:i64
  condbr %big2, ^b3(%y1), ^b5(%y1)
^b5(%z: i64):
  %s1 = add %s, %z
)",
		         ", %s1", " %s"));
		add("storesTheRunningMinimum", {I64, Out, Rows}, "a branch depends on a running state", false,
		    loop("%a: ptr, %out: ptr, %n: i64|ptr, ptr, i64", "i64", ", %lo: i64", ", 50:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %lo
  condbr %t, ^b3, ^b4(%lo)
^b3:
  %q = add %out, %o
  store %q, %v
  br ^b4(%v)
^b4(%lo1: i64):
)",
		         ", %lo1", " %lo"));
		add("branchToOneBlock", {I64, Out, Rows, Bound}, "a branch to one block", false,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", "", "", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3(%v), ^b3(%c)
^b3(%x: i64):
  %q = add %out, %o
  store %q, %x
)",
		         "", " %n"));
		add("lastOfSome", {I64, Rows, Bound}, "a state is set, not updated", false,
		    loop("%a: ptr, %n: i64, %c: i64|ptr, i64, i64", "i64", ", %s: i64", ", 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%s)
^b3:
  br ^b4(%v)
^b4(%s1: i64):
)",
		         ", %s1", " %s"));
		add("countsTheRecords", {I64, Rows}, "a value depends on a running state", false,
		    loop("%a: ptr, %n: i64|ptr, i64", "i64", ", %hi: i64, %k: i64", ", 0:i64, 0:i64", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.gt.s %v, %hi
  %hi1 = select %t, %v, %hi
  %one = select %t, 1:i64, 0:i64
  %k1 = add %k, %one
)",
		         ", %hi1, %k1", " %k"));
		add("counterWithAnotherSign", {I64, Out, Rows, Bound}, "the counter is widened with another sign", false,
		    R"(nir 1.0

func export @kernel : (ptr, ptr, i64, i64) -> i64 {
^b0(%a: ptr, %out: ptr, %n64: i64, %c: i64):
  %n = cast.trunc %n64 : i32
  %c32 = cast.trunc %c : i32
  %start = band %c32, 7:i32
  br ^b1(%start)
^b1(%i: i32):
  %more = cmp.lt.s %i, %n
  condbr %more, ^b2, ^b9
^b2:
  %w = cast.zext %i : i64
  %o = mul %w, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %q = add %out, %o
  store %q, %v
  %i1 = add %i, 1:i32
  br ^b1(%i1)
^b9:
  %r = cast.sext %i : i64
  ret %r
}
)");
		add("cursorTwice", {I64, Out, Rows, Bound}, "a row reads a running state", false,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %ko = mul %k, 7:i64
  %kp = add %out, %ko
  %kq = add %kp, %k
  store %kq, %v
  %t = cmp.lt.s %v, %c
  %one = cast.zext %t : i64
  %k1 = add %k, %one
)",
		         ", %k1", " %k"));
		add("readsThroughACursor", {I64, I64, Rows, Bound}, "reads through a running state", false,
		    loop("%a: ptr, %b: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %q: ptr, %s: i64", ", %b, 0:i64",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%q)
^b3:
  %q1 = add %q, 8:i64
  br ^b4(%q1)
^b4(%q2: ptr):
  %w = load %q2 : i64
  %s1 = add %s, %w
)",
		         ", %q2, %s1", " %s"));
		add("readsAtACursor", {I64, I64, Rows, Bound}, "reads what the loop appends", false,
		    loop("%a: ptr, %b: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %q: ptr, %s: i64", ", %b, 0:i64",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %w = load %q : i64
  %s1 = add %s, %w
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%q)
^b3:
  %q1 = add %q, 8:i64
  br ^b4(%q1)
^b4(%q2: ptr):
)",
		         ", %q2, %s1", " %s"));
		add("writesThroughACursor", {I64, Out, Rows, Bound}, "writes through a running state", false,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %q: ptr", ", %out",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4(%q)
^b3:
  %q1 = add %q, 8:i64
  br ^b4(%q1)
^b4(%q2: ptr):
  store %q2, %v
)",
		         ", %q2", " %n"));
		add("cursorAndRow", {I64, Out, Rows, Bound}, "writes through a running state", false,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %ko = mul %k, 8:i64
  %kp = add %out, %ko
  %kq = add %kp, %o
  store %kq, %v
  %t = cmp.lt.s %v, %c
  %one = cast.zext %t : i64
  %k1 = add %k, %one
)",
		         ", %k1", " %k"));
		add("stateInMemory", {I64, Cell, Rows}, "a state is kept in memory", false,
		    loop("%a: ptr, %cell: ptr, %n: i64|ptr, ptr, i64", "i64", "", "", R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %s = load %cell : i64
  %s1 = add %s, %v
  store %cell, %s1
)",
		         "", " %n"));
		add("pointerLoadedLate", {PtrCell, Out, Rows}, "a pointer that is loaded behind a store", false,
		    loop("%cell: ptr, %out: ptr, %n: i64|ptr, ptr, i64", "i64", ", %s: i64", ", 0:i64",
		         R"(  %o = mul %i, 8:i64
  %q = add %out, %o
  store %q, %i
  %p = load %cell : ptr
  %p8 = add %p, 8:i64
  %v = load %p8 : i64
  %s1 = add %s, %v
)",
		         ", %s1", " %s"));
		add("cursorOfOtherRows", {I64, Out, Rows, Bound}, "advances for other rows than it stores", false,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", ", %k: i64", ", 0:i64",
		         R"(  %o = mul %i, 8:i64
  %p = add %a, %o
  %v = load %p : i64
  %t = cmp.lt.s %v, %c
  condbr %t, ^b3, ^b4
^b3:
  %ko = mul %k, 8:i64
  %kp = add %out, %ko
  store %kp, %v
  br ^b4
^b4:
  %u = cmp.gt.s %v, 0:i64
  %one = cast.zext %u : i64
  %k1 = add %k, %one
)",
		         ", %k1", " %k"));
		add("groupReadElsewhere", {Groups, I64, Out, Out, Rows}, "a row reads the group it updates", false,
		    loop("%g: ptr, %a: ptr, %o1: ptr, %o2: ptr, %n: i64|ptr, ptr, ptr, ptr, i64", "i64", "", "",
		         R"(  %o = mul %i, 4:i64
  %p = add %g, %o
  %v = load %p : i32
  %w = cast.zext %v : i64
  %x = mul %w, 8:i64
  %q = add %o1, %x
  %o8 = mul %i, 8:i64
  %ap = add %a, %o8
  %y = load %ap : i64
  %s = load %q : i64
  %s1 = add %s, %y
  store %q, %s1
  %r = add %o2, %o8
  store %r, %s
)",
		         "", " %n"),
		    true);
		add("dictionaryWithoutPromise", {Index, F64, Out, Rows}, "lookups that would have to be checked", false,
		    loop("%a: ptr, %b: ptr, %out: ptr, %n: i64|ptr, ptr, ptr, i64", "i64", "", "", R"(  %o = mul %i, 4:i64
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
		         "", " %n"));
		// nine columns to read and eight to write, at distances that only the loop knows
		std::string ranges = "  %o = mul %i, 8:i64\n", total = "%i";
		const auto column = [&ranges](const std::string& name, const char* base, int number) {
			const auto bits = std::to_string(number);
			ranges += "  %b" + name + " = band %c, " + bits + ":i64\n  %f" + name + " = shl %b" + name +
			          ", 3:i64\n  %p" + name + " = add " + base + ", %f" + name + "\n  %q" + name + " = add %p" + name +
			          ", %o\n";
		};
		for (int k = 1; k <= 9; ++k) {
			const auto n = "l" + std::to_string(k);
			column(n, "%a", k);
			ranges += "  %v" + n + " = load %q" + n + " : i64\n  %t" + n + " = add " + total + ", %v" + n + "\n";
			total = "%t" + n;
		}
		for (int k = 1; k <= 8; ++k) {
			const auto n = "s" + std::to_string(k);
			column(n, "%out", k);
			ranges += "  store %q" + n + ", " + total + "\n";
		}
		add("manyRanges", {I64, Out, Rows, Bound}, "needs too many overlap checks", false,
		    loop("%a: ptr, %out: ptr, %n: i64, %c: i64|ptr, ptr, i64, i64", "i64", "", "", ranges, "", " %n"));
		std::string rounds = "  %o = mul %i, 8:i64\n  %p = add %a, %o\n  %x0 = load %p : i64\n";
		for (int k = 0; k < 1100; ++k) {
			rounds += "  %x" + std::to_string(k + 1) + " = add %x" + std::to_string(k) + ", %c\n";
		}
		add("largeLoop", {I64, Rows, Bound}, "the loop is too large", false,
		    loop("%a: ptr, %n: i64, %c: i64|ptr, i64, i64", "i64", "", "", rounds + "  store %p, %x1100\n", "", " %n"));
		return all;
	}();
	return kernels;
}

} // namespace nautilus::testing
