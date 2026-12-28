#pragma once

#include <nautilus/Engine.hpp>
#include <nautilus/region.hpp>
#include <nautilus/static.hpp>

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

} // namespace nautilus::engine
