#pragma once

#include <cstdint>
#include <limits>
#include <nautilus/Engine.hpp>
#include <nautilus/region.hpp>
#include <nautilus/select.hpp>
#include <nautilus/static.hpp>
#include <optional>
#include <type_traits>
#include <utility>

/// Fixtures for `engine.foldConstantBranches` (docs/tracing.md): branches on a val<bool> the trace defines as a
/// constant, and the cases where a value only looks like one.
namespace nautilus::engine {

/// The condition is a literal.
val<int32_t> constantTrueBranch(val<int32_t> x) {
	val<bool> enabled = true;
	if (enabled) {
		return x + 1;
	}
	return x * 2;
}

/// The condition is computed from literals.
val<int32_t> constantComparison(val<int32_t> x) {
	val<int32_t> width = 16;
	if (width > 8) {
		x = x + 16;
	} else {
		x = x - 8;
	}
	return x;
}

/// The branch that is never taken holds control flow of its own.
val<int32_t> constantFalseGuardsNestedBranches(val<int32_t> x) {
	val<bool> checkBounds = false;
	if (checkBounds) {
		if (x < 0) {
			x = 0;
		} else if (x > 100) {
			x = 100;
		}
		for (val<int32_t> i = 0; i < x; i = i + 1) {
			if (i % 2 == 0) {
				x = x + 1;
			}
		}
	}
	return x + 1;
}

val<int32_t> wrapToWidth(val<int32_t> value, val<int32_t> width) {
	if (width == 8) {
		return value & 0xff;
	}
	if (width == 16) {
		return value & 0xffff;
	}
	return value;
}

/// A helper written against val<T> is called with a literal.
val<int32_t> constantArgumentToHelper(val<int32_t> x) {
	return wrapToWidth(x, 16);
}

/// The counter starts as a constant but is assigned in the loop: the loop stays a loop.
val<int32_t> constantBoundLoop(val<int32_t> x) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < 10; i = i + 1) {
		sum = sum + x;
	}
	return sum;
}

/// `mode` is assigned on the path that is explored second, after the first path branched on it.
val<int32_t> assignedOnOtherPath(val<int32_t> x) {
	val<int32_t> mode = 0;
	if (x > 10) {
	} else {
		mode = 1;
	}
	if (mode == 0) {
		return x + 100;
	}
	return x - 100;
}

/// The path that assigns `mode` merges before the branch on `mode` is reached for the first time.
val<int32_t> assignedBeforeMerge(val<int32_t> x, val<int32_t> y) {
	val<int32_t> mode = 0;
	if (x > 10) {
	} else {
		mode = 1;
	}
	val<int32_t> result = x + y;
	if (y > 5) {
		result = result + 1;
	} else {
		if (mode == 0) {
			result = result + 100;
		} else {
			result = result - 100;
		}
	}
	return result;
}

/// A flag that is a constant on entry and cleared in the loop it guards.
val<int32_t> firstIterationFlag(val<int32_t> n) {
	val<bool> first = true;
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (first) {
			sum = sum + 100;
			first = false;
		}
		sum = sum + i;
	}
	return sum;
}

/// The only assignment to `mode` sits in a branch that is never taken, so `mode` stays a constant.
val<int32_t> assignedOnlyInDeadBranch(val<int32_t> x) {
	val<bool> debug = false;
	val<int32_t> mode = 0;
	if (debug) {
		mode = 1;
	}
	if (mode == 0) {
		return x + 1;
	}
	return x - 1;
}

/// One constructor call site sees a different literal on each path.
val<int32_t> pathDependentLiteral(val<int32_t> x) {
	val<int32_t> k = (x > 0) ? 1 : 5;
	if (k > 3) {
		return x + 10;
	}
	return x - 10;
}

/// A loop that is only left through a break.
val<int32_t> constantTrueLoop(val<int32_t> n) {
	val<int32_t> i = 0;
	val<bool> always = true;
	while (always) {
		if (i >= n) {
			break;
		}
		i = i + 1;
	}
	return i;
}

/// Every unrolled iteration has constants of its own.
val<int32_t> staticLoopConstants(val<int32_t> x) {
	for (static_val<int32_t> i = 0; i < 4; ++i) {
		val<int32_t> index = static_cast<int32_t>(i);
		if (index % 2 == 0) {
			x = x + index;
		} else {
			x = x * 2;
		}
	}
	return x;
}

/// The constant is created inside the region that branches on it.
val<int32_t> constantInsideRegion(val<int32_t> x) {
	val<int32_t> result = 0;
	region("inside", [&]() {
		val<bool> fast = true;
		if (fast) {
			result = x + 1;
		} else {
			result = x * 2;
		}
	});
	return result;
}

/// The constant is created outside the region and assigned after it.
val<int32_t> constantOutsideRegionAssignedLater(val<int32_t> x) {
	val<int32_t> result = 0;
	val<int32_t> mode = 0;
	for (val<int32_t> i = 0; i < 2; i = i + 1) {
		region("body", [&]() {
			if (mode == 0) {
				result = result + x;
			} else {
				result = result - x;
			}
		});
		mode = 1;
	}
	return result;
}

/// The condition is a constant on one path only: `flag` is assigned under a branch on an argument.
val<int32_t> constantOnOnePath(val<int32_t> x) {
	val<bool> flag = false;
	if (x == 7) {
		flag = true;
	}
	val<int32_t> result = x;
	if (flag) {
		result = result + 1000;
	}
	return result;
}

/// Operations the tracer does not evaluate leave the branch as it is.
val<int32_t> constantFloatComparison(val<int32_t> x) {
	val<double> scale = 2.0;
	if (scale > 1.0) {
		return x + 1;
	}
	return x - 1;
}

// ---------------------------------------------------------------------------------------------------------
// Edge cases
// ---------------------------------------------------------------------------------------------------------

/// A branch is decided in the function, and the region traced after it assigns the constant: the scope of the
/// region takes back a decision of the scope around it.
val<int32_t> constantAssignedInsideRegion(val<int32_t> x) {
	val<int32_t> mode = 0;
	val<int32_t> result = x;
	for (val<int32_t> i = 0; i < 2; i = i + 1) {
		if (mode == 0) {
			result = result + 100;
		} else {
			result = result - 100;
		}
		region("assign", [&]() {
			if (x > 10) {
				mode = 1;
			}
		});
	}
	return result;
}

/// The same between two regions: the constant belongs to the outer one and the inner one assigns it.
val<int32_t> constantAssignedInNestedRegion(val<int32_t> x) {
	val<int32_t> result = x;
	region("outer", [&]() {
		val<int32_t> k = 0;
		for (val<int32_t> i = 0; i < 2; i = i + 1) {
			if (k == 0) {
				result = result + 10;
			} else {
				result = result + 1;
			}
			region("inner", [&]() {
				if (x > 5) {
					k = 1;
				}
			});
		}
	});
	return result;
}

/// A region that only holds a branch that is folded, first thing and last thing in its body.
val<int32_t> regionIsOnlyAConstantBranch(val<int32_t> x) {
	val<int32_t> result = x;
	region("only", [&]() {
		val<bool> off = false;
		if (off) {
			result = result * 2;
		}
	});
	region("only-else", [&]() {
		val<bool> on = true;
		if (on) {
		} else {
			result = result * 3;
		}
	});
	return result + 1;
}

/// Every way of assigning a value takes it out of the constants: `+=`, `++`, `--` and a move assignment.
val<int32_t> everyKindOfAssignment(val<int32_t> x) {
	val<int32_t> a = 1;
	val<int32_t> b = 1;
	val<int32_t> c = 1;
	val<int32_t> d = 1;
	val<int32_t> result = 0;
	for (val<int32_t> i = 0; i < x; i = i + 1) {
		if (a == 1) {
			result = result + 1;
		}
		if (b == 1) {
			result = result + 10;
		}
		if (c == 1) {
			result = result + 100;
		}
		if (d == 1) {
			result = result + 1000;
		}
		a += 1;
		++b;
		c--;
		val<int32_t> seven = 7;
		d = std::move(seven);
	}
	return result;
}

/// Two decisions depend on `k`, one on `k` and `j`, one on `j` alone: assigning `k` takes back the first three.
val<int32_t> decisionsSharingAValue(val<int32_t> x) {
	val<int32_t> k = 3;
	val<int32_t> j = 4;
	val<int32_t> result = 0;
	for (val<int32_t> i = 0; i < 2; i = i + 1) {
		if (k == 3) {
			result = result + 1;
		}
		val<bool> stillThree = k == 3;
		if (stillThree) {
			result = result + 10;
		}
		if (k + j == 7) {
			result = result + 100;
		}
		if (j == 4) {
			result = result + 1000;
		}
		if (x > 0) {
			k = 5;
		}
	}
	return result;
}

/// A comparison keeps the value its operands had when it was computed, also when one is assigned afterwards.
val<int32_t> conditionComputedBeforeAssignment(val<int32_t> x) {
	val<int32_t> k = 3;
	val<bool> wasThree = k == 3;
	if (x > 0) {
		k = 5;
	}
	val<int32_t> result = x;
	if (wasThree) {
		result = result + 10;
	}
	if (k == 3) {
		result = result + 100;
	}
	return result;
}

/// The branches on `b` sit in both directions of a branch on `a`, whose decision is taken back.
val<int32_t> decisionInsideDecisionTakenBack(val<int32_t> x) {
	val<int32_t> a = 1;
	val<int32_t> b = 2;
	val<int32_t> result = x;
	for (val<int32_t> i = 0; i < 2; i = i + 1) {
		if (a == 1) {
			if (b == 2) {
				result = result + 1;
			} else {
				result = result + 10;
			}
		} else {
			if (b == 2) {
				result = result + 100;
			} else {
				result = result + 1000;
			}
		}
		if (x > 3) {
			a = 2;
		}
	}
	return result;
}

/// The decision is taken back from a path that is explored long after it was taken.
val<int32_t> takenBackByTheLastPath(val<int32_t> x) {
	val<int32_t> mode = 0;
	val<int32_t> result = 0;
	if (x > 100) {
		result = result + 1;
	} else if (x > 50) {
		result = result + 2;
	} else if (x > 25) {
		result = result + 3;
	} else {
		mode = 7;
	}
	if (mode == 0) {
		result = result + 10;
	} else {
		result = result + 20;
	}
	if (mode + 1 == 1) {
		result = result + 100;
	}
	return result;
}

inline val<int32_t> addOnes(val<int32_t> value, int depth) {
	return depth == 0 ? value : addOnes(value + 1, depth - 1);
}

inline val<int32_t> doubled(val<int32_t> value, int depth) {
	return depth == 0 ? value : doubled(value + value, depth - 1);
}

/// Conditions that are constants, but are computed from more values than the tracer looks at.
val<int32_t> conditionFromManyValues(val<int32_t> x) {
	val<int32_t> result = x;
	// Short enough to be evaluated.
	if (addOnes(val<int32_t>(0), 10) == 10) {
		result = result + 1;
	}
	// A chain of a hundred additions.
	if (addOnes(val<int32_t>(0), 100) == 100) {
		result = result + 10;
	}
	// Ten additions, but every one uses the one before it twice.
	if (doubled(val<int32_t>(1), 10) == 1024) {
		result = result + 100;
	}
	return result;
}

/// One helper, called with three different literals.
val<int32_t> helperCalledWithDifferentConstants(val<int32_t> x) {
	return wrapToWidth(x, 8) + wrapToWidth(x, 16) + wrapToWidth(x, 32);
}

/// Constants on either side of `&&`, `||` and `!`, next to conditions that are not constants.
val<int32_t> logicalOperatorsOnConstants(val<int32_t> x) {
	val<bool> on = true;
	val<bool> off = false;
	val<int32_t> result = 0;
	if (on && x > 3) {
		result = result + 1;
	}
	if (off && x > 3) {
		result = result + 10;
	}
	if (x > 5 || on) {
		result = result + 100;
	}
	if (x > 5 || off) {
		result = result + 1000;
	}
	if (!off) {
		result = result + 10000;
	}
	if (!(on && !off)) {
		result = result + 100000;
	}
	return result;
}

/// The condition is selected from constants, by a constant and by an argument.
val<int32_t> selectedConstants(val<int32_t> x) {
	val<bool> on = true;
	val<int32_t> result = 0;
	val<int32_t> byConstant = select(on, val<int32_t>(4), val<int32_t>(9));
	if (byConstant == 4) {
		result = result + 1;
	}
	val<int32_t> byArgument = select(x > 0, val<int32_t>(4), val<int32_t>(9));
	if (byArgument == 4) {
		result = result + 10;
	}
	return result;
}

enum class FoldMode : uint8_t { Fast = 1, Safe = 2 };

/// A constant of an enum type.
val<int32_t> constantEnum(val<int32_t> x) {
	val<FoldMode> mode = FoldMode::Safe;
	if (mode == FoldMode::Fast) {
		return x + 1;
	}
	if (mode != FoldMode::Safe) {
		return x + 2;
	}
	return x + 3;
}

/// A null pointer is a constant the tracer leaves alone.
val<int32_t> constantNullPointer(val<int32_t> x) {
	val<int32_t*> pointer = nullptr;
	if (pointer == nullptr) {
		return x + 1;
	}
	return x - 1;
}

/// One call site that constructs a value from a different literal each time it is reached, in a loop the tracer
/// does not see.
val<int32_t> literalChangesAtOneCallSite(val<int32_t> x) {
	val<int32_t> result = x;
	for (int index = 0; index < 3; index++) {
		val<int32_t> k = index;
		if (k == 0) {
			result = result + 1;
		} else {
			result = result + 10;
		}
	}
	return result;
}

/// A loop on a constant that is left through `return`, and one that is not left at all behind it.
val<int32_t> constantLoopLeftByReturn(val<int32_t> x) {
	val<bool> always = true;
	val<int32_t> i = 0;
	while (always) {
		if (i >= x) {
			return i * 2;
		}
		i = i + 1;
	}
	return i;
}

/// The value is created by a different constructor call on each path, so the branch on it is traced once for
/// each of them, with a constant of its own.
val<int32_t> pathDependentValue(val<int32_t> x) {
	val<int32_t> k = (x > 0) ? val<int32_t>(1) : val<int32_t>(5);
	if (k > 3) {
		return x + 10;
	}
	return x - 10;
}

/// A decision for the false direction that is taken back.
val<int32_t> decidedFalseThenAssigned(val<int32_t> n) {
	val<bool> seen = false;
	val<int32_t> result = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (seen) {
			result = result + 10;
		} else {
			result = result + 1;
		}
		seen = true;
	}
	return result;
}

/// Nothing leaves the loop in this region, so no path through the region reaches its end unless the direction
/// the constant rules out is traced as well. It can be compiled, not called.
val<int32_t> endlessConstantLoopInRegion(val<int32_t> x) {
	region("endless", [&]() {
		val<bool> always = true;
		while (always) {
			x = x + 1;
		}
	});
	return x;
}

/// A region in a loop, with a constant of its own.
val<int32_t> regionInLoopWithConstant(val<int32_t> x) {
	val<int32_t> result = 0;
	for (val<int32_t> i = 0; i < x; i = i + 1) {
		region("step", [&]() {
			val<int32_t> stride = 2;
			if (stride == 2) {
				result = result + i;
			} else {
				result = result - i;
			}
		});
	}
	return result;
}

/// The constant belongs to the region, and a path through the region that is explored later assigns it.
val<int32_t> regionConstantAssignedInRegion(val<int32_t> x) {
	val<int32_t> result = x;
	region("local", [&]() {
		val<int32_t> mode = 0;
		for (val<int32_t> i = 0; i < 2; i = i + 1) {
			if (mode == 0) {
				result = result + 100;
			} else {
				result = result - 100;
			}
			if (x > 10) {
				mode = 1;
			}
		}
	});
	return result;
}

/// Operands of different types are converted before they are compared.
val<int32_t> constantsOfMixedTypes(val<int32_t> x) {
	val<int32_t> result = x;
	int32_t bit = 1;
	const auto note = [&](const val<bool>& condition) {
		if (condition) {
			result = result + bit;
		}
		bit = bit * 2;
	};
	val<int32_t> minusOne = -1;
	val<uint32_t> one = 1;
	val<int8_t> small = -128;
	val<uint8_t> byte = 200;
	val<int64_t> wide = -1;
	val<uint64_t> huge = std::numeric_limits<uint64_t>::max();
	val<bool> yes = true;
	note(minusOne < one);
	note(minusOne > one);
	note(small < byte);
	note(byte > small);
	note(wide == huge);
	note(wide < one);
	note(huge > minusOne);
	note(small < wide);
	note(byte + byte > 255);
	note(small - 1 < small);
	note(static_cast<val<int32_t>>(yes) == 1);
	note(static_cast<val<int8_t>>(byte) < 0);
	note(static_cast<val<uint8_t>>(minusOne) == 255);
	note(static_cast<val<uint64_t>>(small) > huge - 200);
	note(static_cast<val<int64_t>>(byte) == 200);
	return result;
}

/// A constructor call site that sees a second literal on a path that is replayed afterwards, with an assignment
/// to the value in the part that is replayed.
val<int32_t> literalAssignedThenReplayed(val<int32_t> x, val<int32_t> y) {
	int literal = 1;
	bool second = false;
	if (x > 0) {
	} else {
		literal = 5;
		second = true;
	}
	val<int32_t> k = literal;
	std::optional<val<int32_t>> extra;
	if (second) {
		extra.emplace(x);
	}
	k = k + y;
	val<int32_t> result = 0;
	if (y > 2) {
		result = k + 1;
	} else {
		result = k + 2;
	}
	if (k > 3) {
		result = result + 100;
	}
	return result;
}

/// Nothing leaves this loop. It can be compiled, not called.
val<int32_t> endlessConstantLoop(val<int32_t> x) {
	val<bool> always = true;
	while (always) {
		x = x + 1;
	}
	return x;
}

/// Every comparison and operation the tracer evaluates, for the values at the edges of @p T. The result records
/// the direction of every branch, so it differs from the one of the interpreter if a single branch is decided
/// the wrong way.
template <typename T>
val<uint64_t> constantsAtTheEdges(val<uint64_t> seed) {
	static constexpr T edges[] = {std::numeric_limits<T>::min(),
	                              static_cast<T>(std::numeric_limits<T>::min() + 1),
	                              static_cast<T>(-1),
	                              T {0},
	                              T {1},
	                              T {2},
	                              T {7},
	                              static_cast<T>(std::numeric_limits<T>::max() - 1),
	                              std::numeric_limits<T>::max()};
	static constexpr size_t count = sizeof(edges) / sizeof(edges[0]);
	val<uint64_t> result = seed;
	const auto note = [&](const val<bool>& condition) {
		if (condition) {
			result = result * 31 + 1;
		} else {
			result = result * 31 + 2;
		}
	};
	for (static_val<size_t> i = 0; i < count; ++i) {
		for (static_val<size_t> j = 0; j < count; ++j) {
			const T left = edges[i];
			const T right = edges[j];
			val<T> a = left;
			val<T> b = right;
			note(a == b);
			note(a != b);
			note(a < b);
			note(a <= b);
			note(a > b);
			note(a >= b);
			// Signed arithmetic that does not fit is not defined; the unsigned types cover the wraparound.
			T ignored {};
			const bool promoted = sizeof(T) < sizeof(int);
			if (!std::is_signed_v<T> || promoted || !__builtin_add_overflow(left, right, &ignored)) {
				note(a + b == a);
			}
			if (!std::is_signed_v<T> || promoted || !__builtin_sub_overflow(left, right, &ignored)) {
				note(a - b < a);
			}
			if (!std::is_signed_v<T> || promoted || !__builtin_mul_overflow(left, right, &ignored)) {
				note(a * b > b);
			}
			note((a & b) == b);
			note((a | b) == a);
			note((a ^ b) < a);
			note(~a < b);
			// Division by zero and the one quotient that does not fit are not defined.
			const bool divisible = right != 0 && !(std::is_signed_v<T> && left == std::numeric_limits<T>::min() &&
			                                       right == static_cast<T>(-1));
			if (divisible) {
				note(a / b > b);
				note(a % b == a);
			}
			// Neither is a shift by a negative amount or by the width of the type and more.
			if (right >= 0 && static_cast<uint64_t>(right) < sizeof(T) * 8) {
				note((a >> b) == a);
				if (left >= 0) {
					note((a << b) > a);
				}
			}
			note(static_cast<val<int8_t>>(a) < static_cast<val<int8_t>>(b));
			note(static_cast<val<uint16_t>>(a) < static_cast<val<uint16_t>>(b));
			note(static_cast<val<int64_t>>(a) < static_cast<val<int64_t>>(b));
			note(static_cast<val<uint64_t>>(a) < static_cast<val<uint64_t>>(b));
		}
	}
	return result;
}

} // namespace nautilus::engine
