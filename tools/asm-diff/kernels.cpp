// asm-diff kernels (tools/asm-diff): loops that run long enough for the quality of the generated code to show, in the
// shapes that matter: counted loops, array walks at every element size, nested loops, selects, narrow and float
// arithmetic, internal and external calls.
//
//   nautilus-asm-kernels run [reps [kernel [backend]]]
//                                              steady-state microseconds per call, best of reps; pin the process to one
//                                              core. The backend is asmjit unless named (tbc, tbc-jit, mlir, cpp); an
//                                              empty kernel name runs all of them
//   nautilus-asm-kernels compare [reps [kernel [backend...]]]
//                                              the same for several backends (asmjit and tbc-jit unless named), timed
//                                              in alternation, with the ratio of each to the first one and its
//                                              geometric mean
//   nautilus-asm-kernels dump [kernel]         the assembly of every kernel, after a line "== kernel"
//                                              (tools/asm-diff/loop-diff.py counts the instructions of the loops)
//
// Same source on every branch, so it also runs against `main`.
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>
using namespace nautilus;
using Clock = std::chrono::steady_clock;

val<int32_t> fib(val<int32_t> n) {
	val<int32_t> a = 0, b = 1, c;
	for (val<int> i = 2; i <= n; i = i + 1) {
		c = a + b;
		a = b;
		b = c;
	}
	return b;
}
val<int64_t> callCalleeBody(val<int64_t> x, val<int64_t> y) {
	return x * 2 + y;
}
static auto callBenchCallee = NautilusFunction {"callBenchCallee", callCalleeBody};
val<int64_t> internalCallLoop(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = callBenchCallee(acc, val<int64_t>(1));
	}
	return acc;
}
int64_t nativeAdd(int64_t a, int64_t b) noexcept {
	return a + b;
}
// the same callee, but one that may throw: the exception is captured and checked for after the call
int64_t throwingAdd(int64_t a, int64_t b) {
	return a + b;
}
val<int64_t> throwingCallLoop(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = invoke(throwingAdd, acc, val<int64_t>(1));
	}
	return acc;
}
val<int64_t> externalCallLoop(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = invoke(nativeAdd, acc, val<int64_t>(1));
	}
	return acc;
}
val<int32_t> sumArr(val<int32_t*> array, val<int32_t> length) {
	val<int32_t> s = val<int32_t>(0);
	for (val<int32_t> i = 0; i < length; i = i + 1) {
		val<int32_t> v = array[i];
		s = s + v;
	}
	return s;
}
// branchy: forty ifs in a row, unrolled by a static loop
val<int32_t> chain(val<int32_t> x) {
	val<int32_t> r = 0;
	for (static_val<int> i = 0; i < 40; i++) {
		if (x > i * 3) {
			r = r + (x ^ i);
		} else {
			r = r - i;
		}
	}
	return r;
}
// nested counted loops over a matrix
val<int64_t> nested(val<int32_t*> m, val<int32_t> rows, val<int32_t> cols) {
	val<int64_t> s = 0;
	for (val<int32_t> i = 0; i < rows; i = i + 1) {
		for (val<int32_t> j = 0; j < cols; j = j + 1) {
			val<int32_t> v = m[i * cols + j];
			s = s + static_cast<val<int64_t>>(v);
		}
	}
	return s;
}
// more live values than registers: the innermost loop needs only some of them
val<int64_t> matmul(val<int64_t*> a, val<int64_t*> b, val<int64_t*> c, val<int32_t> n) {
	val<int64_t> trace = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		for (val<int32_t> j = 0; j < n; j = j + 1) {
			val<int64_t> s = 0;
			for (val<int32_t> k = 0; k < n; k = k + 1) {
				s = s + a[i * n + k] * b[k * n + j];
			}
			c[i * n + j] = s;
			trace = trace + s;
		}
	}
	return trace;
}
// loops one after the other, each with values of its own, and results of all of them that stay live
val<int64_t> phases(val<int64_t*> a, val<int64_t*> b, val<int32_t*> c, val<int32_t> n, val<int64_t> k, val<int64_t> l) {
	val<int64_t> sumA = 0, xorA = 0, sumB = 0, maxB = 0, sumC = 0, countC = 0, mixed = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = a[i] * k;
		sumA = sumA + v;
		xorA = xorA ^ (v + l);
	}
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = b[i] + l;
		sumB = sumB + v * k;
		maxB = select(v > maxB, v, maxB);
	}
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = static_cast<val<int64_t>>(c[i]);
		sumC = sumC + (v ^ l);
		countC = countC + select(v > k, l, k);
	}
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		mixed = mixed + (a[i] ^ b[i]) * l;
	}
	return sumA + xorA * 3 + sumB * 5 + maxB * 7 + sumC * 9 + countC * 11 + mixed;
}
// three loads at a stride of 3 elements
val<int32_t> stride3(val<int32_t*> a, val<int32_t> n) {
	val<int32_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		s = s + a[i * 3] + a[i * 3 + 1] * 2 + a[i * 3 + 2];
	}
	return s;
}
// load, multiply-add, store: y[i] = a * x[i] + y[i]
val<int64_t> axpyI64(val<int64_t*> x, val<int64_t*> y, val<int32_t> n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		y[i] = x[i] * 3 + y[i];
	}
	return y[0];
}
val<double> axpyF64(val<double*> x, val<double*> y, val<int32_t> n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		y[i] = x[i] * 1.5 + y[i];
	}
	return y[0];
}
val<float> dotF32(val<float*> x, val<float*> y, val<int32_t> n) {
	val<float> s = 0.0f;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		s = s + x[i] * y[i];
	}
	return s;
}
// a select in the loop body
val<int64_t> selectLoop(val<int64_t*> x, val<int32_t> n, val<int64_t> t) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = x[i];
		acc = acc + select(v > t, v, t);
	}
	return acc;
}
// a branch in the loop body, a compare against zero
val<int32_t> countNonZero(val<int32_t*> x, val<int32_t> n) {
	val<int32_t> c = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (x[i] != 0) {
			c = c + 1;
		}
	}
	return c;
}
// a running sum behind a filter; on random data the branch is mispredicted every other time
val<int64_t> filterSum(val<int32_t*> x, val<int32_t> n, val<int32_t> t) {
	val<int64_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> v = x[i];
		if (v < t) {
			s = s + static_cast<val<int64_t>>(v);
		}
	}
	return s;
}
// the maximum of floats, as an aggregation writes it
val<double> maxF64(val<double*> x, val<int32_t> n) {
	val<double> m = x[0];
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<double> v = x[i];
		m = select(v > m, v, m);
	}
	return m;
}
// a float compare that decides a branch
val<int32_t> countAboveF64(val<double*> x, val<int32_t> n, val<double> t) {
	val<int32_t> c = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (x[i] > t) {
			c = c + 1;
		}
	}
	return c;
}
// integers converted to float
val<double> sumToF64(val<int32_t*> x, val<int32_t> n) {
	val<double> s = 0.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> v = x[i];
		s = s + static_cast<val<double>>(v);
	}
	return s;
}
// division and remainder by constants: a digit sum, buckets of a hash
val<int64_t> divConstI32(val<int32_t*> x, val<int32_t> n) {
	val<int64_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> v = x[i] + i;
		s = s + static_cast<val<int64_t>>(v / 10) + static_cast<val<int64_t>>(v % 8);
	}
	return s;
}
val<uint64_t> remConstU64(val<uint64_t*> x, val<int32_t> n) {
	val<uint64_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		s = s + (x[i] + s) % val<uint64_t>(uint64_t {1009});
	}
	return s;
}
// narrow integers
val<int8_t> narrow8(val<int8_t*> x, val<int32_t> n) {
	val<int8_t> a = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int8_t> v = x[i];
		a = a * val<int8_t>((int8_t) 3) + v;
	}
	return a;
}
val<int16_t> narrow16(val<int16_t*> x, val<int32_t> n) {
	val<int16_t> a = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int16_t> v = x[i];
		a = a * val<int16_t>((int16_t) 5) + v;
	}
	return a;
}
// an internal call with six arguments
val<int64_t> manyArgsBody(val<int64_t> a, val<int64_t> b, val<int64_t> c, val<int64_t> d, val<int64_t> e,
                          val<int64_t> f) {
	return a + b * 2 + c * 3 + d + e + f;
}
static auto manyArgsCallee = NautilusFunction {"manyArgsCallee", manyArgsBody};
val<int64_t> manyArgsLoop(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = manyArgsCallee(acc, val<int64_t>(i), acc, val<int64_t>(2), val<int64_t>(3), val<int64_t>(4));
	}
	return acc;
}
// the same with a native callee
int64_t nativeMany(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f) noexcept {
	return a + b * 2 + c * 3 + d + e + f;
}
val<int64_t> manyArgsNative(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = invoke(nativeMany, acc, val<int64_t>(i), acc, val<int64_t>(2), val<int64_t>(3), val<int64_t>(4));
	}
	return acc;
}

// ---- query shapes ----
// TPC-H Q6: a scan of columns behind a conjunction of range predicates
val<int64_t> scanFilter(val<int32_t*> date, val<int64_t*> discount, val<int64_t*> price, val<int32_t> n) {
	val<int64_t> revenue = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> d = date[i];
		val<int64_t> c = discount[i];
		if (d >= 100 && d < 900 && c >= val<int64_t>(int64_t {2}) && c <= val<int64_t>(int64_t {7})) {
			revenue = revenue + price[i] * c;
		}
	}
	return revenue;
}
// TPC-H Q1: aggregates that are updated in memory, in a group found by a key
struct GroupRow {
	int64_t count, sum;
	double total;
	int64_t disc;
};
val<int64_t> groupUpdate(val<int32_t*> key, val<int64_t*> value, val<double*> amount, val<int8_t*> groups,
                         val<int32_t> n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> g = static_cast<val<int64_t>>(key[i] & 7);
		val<int8_t*> row = groups + g * val<int64_t>((int64_t) sizeof(GroupRow));
		auto count = static_cast<val<int64_t*>>(row);
		auto sum = static_cast<val<int64_t*>>(row + val<int64_t>(int64_t {8}));
		auto total = static_cast<val<double*>>(row + val<int64_t>(int64_t {16}));
		auto disc = static_cast<val<int64_t*>>(row + val<int64_t>(int64_t {24}));
		*count = *count + 1;
		*sum = *sum + value[i];
		*total = *total + amount[i];
		*disc = *disc - value[i];
	}
	return *static_cast<val<int64_t*>>(groups);
}
// a hash probe: hash the key, load the bucket, follow the chain
struct ChainEntry {
	ChainEntry* next;
	uint64_t hash;
	int64_t key, value;
};
val<int64_t> hashProbe(val<int8_t*> buckets, val<int64_t*> keys, val<int32_t> n, val<uint64_t> mask) {
	val<int64_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> k = keys[i];
		val<uint64_t> h = static_cast<val<uint64_t>>(k);
		h = h ^ (h >> val<uint64_t>(uint64_t {33}));
		h = h * val<uint64_t>(uint64_t {0xff51afd7ed558ccdULL});
		h = h ^ (h >> val<uint64_t>(uint64_t {33}));
		val<int8_t*> e = *static_cast<val<int8_t**>>(buckets + (h & mask) * val<uint64_t>(uint64_t {8}));
		while (e != nullptr) {
			if (*static_cast<val<uint64_t*>>(e + val<int64_t>(int64_t {8})) == h &&
			    *static_cast<val<int64_t*>>(e + val<int64_t>(int64_t {16})) == k) {
				s = s + *static_cast<val<int64_t*>>(e + val<int64_t>(int64_t {24}));
			}
			e = *static_cast<val<int8_t**>>(e);
		}
	}
	return s;
}
// more values than registers: columns, aggregates and thresholds around a nested loop. The values of the inner loop
// belong into registers, those of the outer one onto the stack
val<int64_t> registerPressure(val<int64_t*> a, val<int64_t*> b, val<int64_t*> c, val<int64_t*> d, val<int32_t> rows,
                              val<int32_t> cols) {
	val<int64_t> s0 = 0, s1 = 1, s2 = 2, s3 = 3, s4 = 4, s5 = 5;
	for (val<int32_t> i = 0; i < rows; i = i + 1) {
		val<int64_t> x = a[i], y = b[i], z = c[i], w = d[i];
		val<int64_t> inner = 0, last = x;
		for (val<int32_t> j = 0; j < cols; j = j + 1) {
			val<int64_t> v = a[j];
			inner = inner + v * last;
			last = v ^ inner;
		}
		s0 = s0 + x;
		s1 = s1 ^ (y + inner);
		s2 = s2 + z * inner;
		s3 = s3 - w;
		s4 = s4 + (x ^ y);
		s5 = s5 + (z ^ last);
	}
	return s0 ^ s1 ^ s2 ^ s3 ^ s4 ^ s5;
}
// a filter per batch, right after a call, and a deeper loop that reads more columns than there are registers. The
// columns win the registers, but the call has emptied most of them: the filter's loop has to use those instead of the
// stack
void nextBatch(int64_t) {
}
val<int64_t> filterAfterCall(val<int64_t*> columns, val<int32_t*> keys, val<int32_t*> selection, val<int32_t> n) {
	constexpr int COLUMNS = 24;
	std::array<val<int64_t>, COLUMNS> column;
	for (static_val<int> c = 0; c < COLUMNS; c++) {
		column[c] = columns[c];
	}
	val<int64_t> sum = 0;
	for (val<int64_t> batch = 0; batch < 8; batch = batch + 1) {
		invoke({.modRefInfo = ModRefInfo::Ref, .noUnwind = true}, nextBatch, batch);
		val<int64_t> selected = 0;
		for (val<int32_t> i = 0; i < n; i = i + 1) {
			val<int32_t> key = keys[i];
			selection[selected] = i;
			selected = selected + select(key < 500, val<int64_t>(1), val<int64_t>(0));
		}
		for (val<int64_t> s = 0; s < selected; s = s + 64) {
			val<int32_t> row = selection[s];
			val<int64_t> hash = row;
			for (val<int32_t> round = 0; round < 2; round = round + 1) {
				for (static_val<int> c = 0; c < COLUMNS; c++) {
					hash = (hash ^ column[c]) + (hash << 1);
				}
			}
			sum = sum + hash;
		}
	}
	return sum;
}
// a column of bools that decides a branch, and one that is written
val<int32_t> boolColumn(val<bool*> in, val<bool*> out, val<int32_t*> x, val<int32_t> n) {
	val<int32_t> c = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<bool> valid = in[i];
		if (valid) {
			c = c + x[i] * 3;
		}
		out[i] = valid && x[i] > 500;
	}
	return c;
}
// a disjunction, and a value that several conditions decide
val<int32_t> inList(val<int32_t*> x, val<int32_t> n) {
	val<int32_t> c = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> v = x[i];
		if (v == 3 || v == 77 || v == 500 || v == 901) {
			c = c + v * 5;
		}
	}
	return c;
}
// bytes compared until they differ: the loop condition loads
val<int32_t> commonPrefix(val<int8_t*> a, val<int8_t*> b, val<int32_t> n) {
	val<int32_t> i = 0;
	while (i < n && a[i] == b[i]) {
		i = i + 1;
	}
	return i;
}

// SUM(CASE WHEN key < t THEN amount ELSE 0 END): a float chosen by a compare of integers
val<double> caseSumF64(val<int32_t*> key, val<double*> amount, val<int32_t> n, val<int32_t> t) {
	val<double> s = 0.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		s = s + select(key[i] < t, val<double>(amount[i]), val<double>(0.0));
	}
	return s;
}
// the same with the sum in the choice
val<double> conditionalSumF64(val<int32_t*> key, val<double*> amount, val<int32_t> n, val<int32_t> t) {
	val<double> s = 0.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		s = select(key[i] < t, s + amount[i], s);
	}
	return s;
}
// a choice between two floats, by a compare of floats that is neither a minimum nor a maximum
val<double> selectF64(val<double*> x, val<double*> y, val<int32_t> n, val<double> t) {
	val<double> s = 0.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<double> v = x[i], w = y[i];
		s = s + select(v > t, v, w);
	}
	return s;
}
// a filter of ranges and of two dictionaries, which marks the rows that pass without a branch
val<int64_t> filterRanges(val<int64_t*> x, val<uint8_t*> first, val<uint8_t*> second, val<int32_t*> selection,
                          val<int64_t> n) {
	val<int64_t> selected = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = x[i];
		val<bool> passes = v <= 11 || (v >= 100 && v <= 200) || (v >= 300 && v <= 400);
		passes = passes && first[i] != 0 && second[i] != 0;
		selection[selected] = static_cast<val<int32_t>>(i);
		selected = selected + select(passes, val<int64_t>(1), val<int64_t>(0));
	}
	return selected;
}
// a column with a bitmap of its valid rows
val<int64_t> validitySum(val<uint8_t*> valid, val<int64_t*> x, val<int32_t> n) {
	val<int64_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> bits = static_cast<val<int32_t>>(valid[i >> 3]);
		if (((bits >> (i & 7)) & 1) != 0) {
			s = s + x[i];
		}
	}
	return s;
}
// a flag of a word that decides a branch
val<int64_t> flagSum(val<int32_t*> flags, val<int64_t*> x, val<int32_t> n) {
	val<int64_t> s = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if ((flags[i] & 4) != 0) {
			s = s + x[i];
		}
	}
	return s;
}
// integers of a few bits each, packed into words: shifts by amounts that vary
val<uint64_t> unpackBits(val<uint64_t*> words, val<uint64_t> n, val<uint64_t> width) {
	val<uint64_t> s = 0;
	val<uint64_t> mask = (val<uint64_t>(uint64_t {1}) << width) - val<uint64_t>(uint64_t {1});
	for (val<uint64_t> i = uint64_t {0}; i < n; i = i + val<uint64_t>(uint64_t {1})) {
		val<uint64_t> bit = i * width;
		val<uint64_t> shift = bit & val<uint64_t>(uint64_t {63});
		val<uint64_t> word = bit >> val<uint64_t>(uint64_t {6});
		val<uint64_t> low = words[word], high = words[word + val<uint64_t>(uint64_t {1})];
		low = low >> shift;
		high = (high << val<uint64_t>(uint64_t {1})) << (shift ^ val<uint64_t>(uint64_t {63}));
		s = s + ((low | high) & mask);
	}
	return s;
}
// a hash that rotates (a round of xxHash per value)
val<uint64_t> rotateHash(val<uint64_t*> x, val<int32_t> n) {
	val<uint64_t> h = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		h = h + x[i] * val<uint64_t>(uint64_t {0xC2B2AE3D27D4EB4FULL});
		h = (h << val<uint64_t>(uint64_t {31})) | (h >> val<uint64_t>(uint64_t {33}));
		h = h * val<uint64_t>(uint64_t {0x9E3779B185EBCA87ULL});
	}
	return h;
}

static double us(Clock::duration d) {
	return std::chrono::duration<double, std::micro>(d).count();
}

namespace {
constexpr int N = 1 << 16;
std::vector<int32_t> i32Data(1 << 20, 3);
std::vector<int32_t> i32Out(N);
std::vector<int64_t> i64X(N, 2), i64Y(N, 5), i64Z(N);
std::vector<double> f64X(N, 1.25), f64Y(N, 0.5);
std::vector<float> f32X(N, 1.5f), f32Y(N, 0.75f);
std::vector<int8_t> i8Data(N, 3);
std::vector<int16_t> i16Data(N, 7);
std::vector<int32_t> zeroish(N);
std::vector<uint64_t> u64X(N, 123456789);
std::vector<int32_t> randomI32 = [] {
	std::vector<int32_t> v(N);
	uint32_t state = 1;
	for (auto& x : v) {
		state = state * 1664525u + 1013904223u;
		x = static_cast<int32_t>(state >> 16) % 1000;
	}
	return v;
}();
std::vector<int32_t> randomBits = [] {
	auto v = randomI32;
	for (auto& x : v) {
		x = (x >> 3) & 1;
	}
	return v;
}();
std::vector<double> randomF64(randomI32.begin(), randomI32.end());
std::vector<int64_t> smallI64 = [] {
	std::vector<int64_t> v(N);
	for (size_t i = 0; i < v.size(); ++i) {
		v[i] = randomI32[v.size() - 1 - i] % 11;
	}
	return v;
}();
std::vector<GroupRow> groupRows(8);
std::array<bool, N> boolIn = [] {
	std::array<bool, N> v {};
	for (size_t i = 0; i < v.size(); ++i) {
		v[i] = randomI32[i] % 4 != 0;
	}
	return v;
}();
std::array<bool, N> boolOut {};
// a chained hash table of 4096 keys in 2048 buckets, probed with keys of which every other one is found
constexpr uint64_t HASH_MASK = 2047;
std::vector<ChainEntry> chainEntries(4096);
std::vector<ChainEntry*> chainBuckets = [] {
	std::vector<ChainEntry*> buckets(HASH_MASK + 1, nullptr);
	for (size_t i = 0; i < chainEntries.size(); ++i) {
		const auto key = static_cast<int64_t>(i * 2);
		auto h = static_cast<uint64_t>(key);
		h ^= h >> 33;
		h *= 0xff51afd7ed558ccdULL;
		h ^= h >> 33;
		chainEntries[i] = {buckets[h & HASH_MASK], h, key, key + 1};
		buckets[h & HASH_MASK] = &chainEntries[i];
	}
	return buckets;
}();
std::vector<int64_t> probeKeys = [] {
	std::vector<int64_t> v(N);
	for (size_t i = 0; i < v.size(); ++i) {
		v[i] = static_cast<int64_t>((i * 7919) % 8192);
	}
	return v;
}();
} // namespace

// A kernel: how to compile it on an engine and how to time one call of it.
struct Entry {
	const char* name;
	std::function<std::function<double(int)>(engine::NautilusEngine&)> prepare; // returns: time(batch) in us per call
};

template <typename F, typename Call>
static Entry entry(const char* name, F f, Call call) {
	return Entry {name, [f, call](engine::NautilusEngine& eng) {
		              auto fn = std::make_shared<decltype(eng.registerFunction(f))>(eng.registerFunction(f));
		              return std::function<double(int)>([fn, call](int batch) {
			              auto s = Clock::now();
			              for (int i = 0; i < batch; i++) {
				              volatile auto y = call(*fn);
				              (void) y;
			              }
			              return us(Clock::now() - s) / batch;
		              });
	              }};
}

static std::vector<Entry> entries() {
	std::vector<Entry> e;
	e.push_back(entry("fib", fib, [](auto& fn) { return fn(15000); }));
	e.push_back(entry("internalCallLoop", internalCallLoop, [](auto& fn) { return fn(10000); }));
	e.push_back(entry("externalCallLoop", externalCallLoop, [](auto& fn) { return fn(10000); }));
	e.push_back(entry("throwingCallLoop", throwingCallLoop, [](auto& fn) { return fn(10000); }));
	e.push_back(entry("sumArr", sumArr, [](auto& fn) { return fn(i32Data.data(), (int32_t) i32Data.size()); }));
	e.push_back(entry("chain", chain, [](auto& fn) { return fn(57); }));
	e.push_back(entry("nested", nested, [](auto& fn) { return fn(i32Data.data(), 1024, 1024); }));
	e.push_back(entry("matmul", matmul, [](auto& fn) { return fn(i64X.data(), i64Y.data(), i64Z.data(), 64); }));
	e.push_back(entry("phases", phases, [](auto& fn) {
		return fn(i64X.data(), i64Y.data(), randomI32.data(), N, int64_t {3}, int64_t {5});
	}));
	e.push_back(entry("stride3", stride3, [](auto& fn) { return fn(i32Data.data(), 100000); }));
	e.push_back(entry("axpyI64", axpyI64, [](auto& fn) { return fn(i64X.data(), i64Y.data(), N); }));
	e.push_back(entry("axpyF64", axpyF64, [](auto& fn) { return fn(f64X.data(), f64Y.data(), N); }));
	e.push_back(entry("dotF32", dotF32, [](auto& fn) { return fn(f32X.data(), f32Y.data(), N); }));
	e.push_back(entry("selectLoop", selectLoop, [](auto& fn) { return fn(i64X.data(), N, int64_t {3}); }));
	e.push_back(entry("countNonZero", countNonZero, [](auto& fn) { return fn(zeroish.data(), N); }));
	e.push_back(entry("countRandom", countNonZero, [](auto& fn) { return fn(randomBits.data(), N); }));
	e.push_back(entry("filterSum", filterSum, [](auto& fn) { return fn(randomI32.data(), N, 500); }));
	e.push_back(entry("maxF64", maxF64, [](auto& fn) { return fn(randomF64.data(), N); }));
	e.push_back(entry("countAboveF64", countAboveF64, [](auto& fn) { return fn(randomF64.data(), N, 500.0); }));
	e.push_back(entry("sumToF64", sumToF64, [](auto& fn) { return fn(randomI32.data(), N); }));
	e.push_back(entry("divConstI32", divConstI32, [](auto& fn) { return fn(randomI32.data(), N); }));
	e.push_back(entry("remConstU64", remConstU64, [](auto& fn) { return fn(u64X.data(), N); }));
	e.push_back(entry("narrow8", narrow8, [](auto& fn) { return fn(i8Data.data(), N); }));
	e.push_back(entry("narrow16", narrow16, [](auto& fn) { return fn(i16Data.data(), N); }));
	e.push_back(entry("manyArgsLoop", manyArgsLoop, [](auto& fn) { return fn(10000); }));
	e.push_back(entry("manyArgsNative", manyArgsNative, [](auto& fn) { return fn(10000); }));
	e.push_back(entry("scanFilter", scanFilter,
	                  [](auto& fn) { return fn(randomI32.data(), smallI64.data(), i64X.data(), N); }));
	e.push_back(entry("groupUpdate", groupUpdate, [](auto& fn) {
		return fn(randomI32.data(), i64X.data(), f64X.data(), reinterpret_cast<int8_t*>(groupRows.data()), N);
	}));
	e.push_back(entry("hashProbe", hashProbe, [](auto& fn) {
		return fn(reinterpret_cast<int8_t*>(chainBuckets.data()), probeKeys.data(), N, HASH_MASK);
	}));
	e.push_back(entry("registerPressure", registerPressure,
	                  [](auto& fn) { return fn(i64X.data(), i64Y.data(), smallI64.data(), i64X.data(), 1024, 16); }));
	e.push_back(entry("filterAfterCall", filterAfterCall,
	                  [](auto& fn) { return fn(i64X.data(), randomI32.data(), i32Out.data(), 4096); }));
	e.push_back(entry("filterRanges", filterRanges, [](auto& fn) {
		return fn(i64X.data(), reinterpret_cast<uint8_t*>(randomI32.data()), reinterpret_cast<uint8_t*>(i64Y.data()),
		          i32Out.data(), int64_t {N});
	}));
	e.push_back(entry("boolColumn", boolColumn,
	                  [](auto& fn) { return fn(boolIn.data(), boolOut.data(), randomI32.data(), N); }));
	e.push_back(entry("inList", inList, [](auto& fn) { return fn(randomI32.data(), N); }));
	e.push_back(entry("commonPrefix", commonPrefix, [](auto& fn) { return fn(i8Data.data(), i8Data.data(), N); }));
	e.push_back(entry("caseSumF64", caseSumF64, [](auto& fn) { return fn(randomI32.data(), f64X.data(), N, 500); }));
	e.push_back(entry("conditionalSumF64", conditionalSumF64,
	                  [](auto& fn) { return fn(randomI32.data(), f64X.data(), N, 500); }));
	e.push_back(entry("selectF64", selectF64, [](auto& fn) { return fn(randomF64.data(), f64Y.data(), N, 500.0); }));
	e.push_back(entry("validitySum", validitySum,
	                  [](auto& fn) { return fn(reinterpret_cast<uint8_t*>(randomI32.data()), i64X.data(), N); }));
	e.push_back(entry("flagSum", flagSum, [](auto& fn) { return fn(randomI32.data(), i64X.data(), N); }));
	e.push_back(
	    entry("unpackBits", unpackBits, [](auto& fn) { return fn(u64X.data(), uint64_t {100000}, uint64_t {13}); }));
	e.push_back(entry("rotateHash", rotateHash, [](auto& fn) { return fn(u64X.data(), N); }));
	return e;
}

static engine::Options options(bool dump, const std::string& backend = "asmjit") {
	engine::Options op;
	const bool stitched = backend == "tbc-jit";
	op.setOption("engine.backend", stitched ? std::string("tbc") : backend);
	if (stitched) {
		op.setOption("tbc.mode", std::string("jit"));
	} else if (backend == "tbc") {
		op.setOption("tbc.mode", std::string("interp"));
	} else if (backend == "mlir") {
		op.setOption("mlir.eager_compilation", true);
	}
	if (dump) {
		op.setOption("dump.after_asmjit_assembly", true);
		op.setOption("dump.console", true);
	}
	return op;
}

static int dumpAll(const std::string& only) {
	for (const auto& e : entries()) {
		if (!only.empty() && only != e.name) {
			continue;
		}
		std::printf("== %s\n", e.name);
		std::fflush(stdout);
		engine::NautilusEngine eng(options(true));
		auto timer = e.prepare(eng);
		(void) timer;
		std::fflush(stdout);
	}
	return 0;
}

static int compareBackends(int reps, const std::string& only, const std::vector<std::string>& backends) {
	std::printf("kernel");
	for (const auto& backend : backends) {
		std::printf("\t%s", backend.c_str());
	}
	std::printf("\tratio\n");
	std::vector<double> logSums(backends.size(), 0.0);
	int kernels = 0;
	for (const auto& e : entries()) {
		if (!only.empty() && only != e.name) {
			continue;
		}
		std::vector<std::unique_ptr<engine::NautilusEngine>> engines;
		std::vector<std::function<double(int)>> timers;
		std::vector<int> batches;
		for (const auto& backend : backends) {
			engines.push_back(std::make_unique<engine::NautilusEngine>(options(false, backend)));
			timers.push_back(e.prepare(*engines.back()));
			// the batch is sized so that one timing takes about a millisecond
			int batch = 1;
			while (timers.back()(batch) * batch < 1000.0 && batch < 100000) {
				batch *= 2;
			}
			batches.push_back(batch);
		}
		std::vector<double> best(backends.size(), 1e18);
		for (int r = 0; r < reps; r++) {
			for (size_t i = 0; i < timers.size(); i++) {
				best[i] = std::min(best[i], timers[i](batches[i]));
			}
		}
		std::printf("%s", e.name);
		for (const double time : best) {
			std::printf("\t%.3f", time);
		}
		for (size_t i = 1; i < best.size(); i++) {
			std::printf("\t%.3f", best[i] / best[0]);
			logSums[i] += std::log(best[i] / best[0]);
		}
		std::printf("\n");
		std::fflush(stdout);
		kernels++;
	}
	std::printf("geometric mean");
	for (size_t i = 1; i < backends.size() && kernels > 0; i++) {
		std::printf("\t%.3f", std::exp(logSums[i] / kernels));
	}
	std::printf("\n");
	return 0;
}

int main(int argc, char** argv) {
	if (argc > 1 && std::string(argv[1]) == "dump") {
		return dumpAll(argc > 2 ? argv[2] : "");
	}
	if (argc > 1 && std::string(argv[1]) == "compare") {
		std::vector<std::string> backends(argv + std::min(argc, 4), argv + argc);
		if (backends.empty()) {
			backends = {"asmjit", "tbc-jit"};
		}
		return compareBackends(argc > 2 ? atoi(argv[2]) : 11, argc > 3 ? argv[3] : "", backends);
	}
	const int reps = argc > 2 ? atoi(argv[2]) : 11;
	const std::string only = argc > 3 ? argv[3] : "";
	const std::string backend = argc > 4 ? argv[4] : "asmjit";
	std::printf("kernel\tus\n");
	for (const auto& e : entries()) {
		if (!only.empty() && only != e.name) {
			continue;
		}
		engine::NautilusEngine engine(options(false, backend));
		auto timer = e.prepare(engine);
		if (std::getenv("ONE_CALL") != nullptr) {
			std::printf("%s one call: %.3f\n", e.name, timer(1));
			continue;
		}
		// the batch is sized so that one timing takes about a millisecond
		int batch = 1;
		while (timer(batch) * batch < 1000.0 && batch < 100000) {
			batch *= 2;
		}
		double best = 1e18;
		for (int r = 0; r < reps; r++) {
			best = std::min(best, timer(batch));
		}
		std::printf("%s\t%.3f\n", e.name, best);
		std::fflush(stdout);
	}
	return 0;
}
