// Test cases for nautilus-untraced-state-in-traced-branch. Every line that must produce a warning ends with `// WARN`.

#include <cstdint>
#include <variant>

namespace nautilus {
template <typename T>
struct val {
	val(T) {
	}

	val() = default;

	operator bool() const {
		return true;
	}
};

template <typename T>
val<bool> operator<(const val<T>&, const val<T>&);
template <typename T>
val<T> operator+(const val<T>&, const val<T>&);

template <typename T>
struct static_val {
	static_val(T) {
	}

	operator T() const;
};
} // namespace nautilus

using nautilus::static_val;
using nautilus::val;

void use(val<int64_t>);

// Like NebulaStream's VarVal: a variant of vals and a plain nullable flag
struct VarVal {
	std::variant<val<int64_t>, val<double>> value;
	bool nullable;
};

// A traced loop: the next check of the loop condition merges the iterations
val<int64_t> flagInTracedLoop(val<int64_t> i, val<int64_t> n) {
	bool found = false;
	while (i < n) {
		found = true; // WARN
		i = i + val<int64_t>(1);
	}
	return found ? i : n;
}

// The arm of a conditional operator
val<int64_t> flagInTernary(val<int64_t> a, val<int64_t> b) {
	int64_t count = 0;
	val<int64_t> r = (a < b) ? (count = 1, a) : b; // WARN
	use(r);
	return val<int64_t>(count);
}

class Operator {
public:
	// A member outlives the function
	void open(val<int64_t> a, val<int64_t> b) {
		if (a < b) {
			opened = true; // WARN
		}
	}

private:
	bool opened = false;
};

// A variable captured by reference outlives the lambda
val<int64_t> flagInLambda(val<int64_t> a, val<int64_t> b) {
	bool seen = false;
	auto mark = [&]() {
		if (a < b) {
			seen = true; // WARN
		}
	};
	mark();
	use(a);
	return seen ? a : b;
}

// A class with plain C++ state returned to the caller: reported where the caller keeps it across a traced operation
VarVal choose(val<int64_t> a, val<int64_t> b, VarVal x, VarVal y) {
	VarVal result = x;
	if (a < b) {
		result = y;
	}
	return result;
}
val<int64_t> useChoice(val<int64_t> a, val<int64_t> b, VarVal x, VarVal y) {
	VarVal v = choose(a, b, x, y); // WARN
	use(a);
	return v.nullable ? a : b;
}

// A copy carries the state on
val<int64_t> copiedFlag(val<int64_t> a, val<int64_t> b) {
	bool flag = false;
	if (a < b) {
		flag = true;
	}
	// the copy is reported
	bool copy = flag; // WARN
	flag = false;
	use(a);
	return copy ? a : b;
}

// Passed to an overloaded operator&&: the right operand is traced before the operator reads the flag
val<bool> operator&&(bool, const val<bool>&);
val<int64_t> flagInOverloadedAnd(val<int64_t> a, val<int64_t> b) {
	bool flag = false;
	if (a < b) {
		flag = true; // WARN
	}
	if (flag && (b < a)) {
		return a;
	}
	return b;
}

// Declared inside the arm: a new variable on each path
val<int64_t> declaredInArm(val<int64_t> a, val<int64_t> b) {
	if (a < b) {
		bool local = true;
		local = false;
		use(a);
	}
	return a;
}

// A static_val is part of the snapshot
val<int64_t> staticValFlag(val<int64_t> a, val<int64_t> b) {
	static_val<int> mode = 0;
	if (a < b) {
		mode = 1;
	}
	use(a);
	return mode == 1 ? a : b;
}

// A plain C++ condition: each trace contains only one path
val<int64_t> staticCondition(val<int64_t> a, bool isSigned) {
	bool negate = false;
	if (isSigned) {
		negate = true;
	}
	use(a);
	return negate ? a : a + a;
}

// Read before the next traced operation, in the condition of a plain C++ if
val<int64_t> readInCondition(val<int64_t> a, val<int64_t> b) {
	bool useA = false;
	if (a < b) {
		useA = true;
	}
	if (useA) {
		use(a);
	}
	return b;
}

// Overwritten before the next traced operation
val<int64_t> overwrittenFirst(val<int64_t> a, val<int64_t> b) {
	int64_t steps = 0;
	if (a < b) {
		steps = 1;
	}
	steps = 2;
	use(a);
	return val<int64_t>(steps);
}

// Only vals: traced state
struct Pair {
	val<int64_t> x;
	val<int64_t> y;
};
val<int64_t> valsOnly(val<int64_t> a, val<int64_t> b) {
	Pair p {a, b};
	if (a < b) {
		p = Pair {b, a};
	}
	use(p.x);
	return p.y;
}
