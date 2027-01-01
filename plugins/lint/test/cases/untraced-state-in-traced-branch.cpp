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

// The explicit constructs
template <typename Then, typename Else>
void If(const val<bool>&, Then&& thenBody, Else&& elseBody) {
	thenBody();
	elseBody();
}

template <typename Then>
void If(const val<bool>& condition, Then&& thenBody) {
	If(condition, static_cast<Then&&>(thenBody), [] {});
}

template <typename Cond, typename Body>
void While(Cond&& cond, Body&& body) {
	cond();
	body();
}

template <typename T, typename Body>
void For(val<T> begin, val<T>, Body&& body) {
	body(begin);
}

template <typename Body>
void region(Body&& body) {
	body();
}

template <typename Body>
void StaticFor(int begin, int end, Body&& body) {
	for (int i = begin; i < end; ++i) {
		body(i);
	}
}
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

// An arm of an explicit If is run once: every path behind it reads what the arm wrote, with no operation in between
val<int64_t> flagInIf(val<int64_t> a, val<int64_t> b) {
	bool large = false;
	nautilus::If(a < b, [&] {
		large = true; // WARN
	});
	return large ? a : b;
}

// A static_val is no help there
val<int64_t> staticValInIf(val<int64_t> a, val<int64_t> b) {
	static_val<int> mode = 0;
	nautilus::If(a < b, [&] {
		mode = 1; // WARN
	});
	return mode == 1 ? a : b;
}

// The second arm is run after the first
val<int64_t> readInOtherArm(val<int64_t> a, val<int64_t> b) {
	bool first = false;
	val<int64_t> r = a;
	nautilus::If(
	    a < b,
	    [&] {
		    first = true; // WARN
	    },
	    [&] { r = first ? a : b; });
	return r;
}

// Read in the arm of a second If
val<int64_t> twoIfs(val<int64_t> a, val<int64_t> b) {
	int64_t k = 0;
	val<int64_t> r = a;
	nautilus::If(a < b, [&] {
		k = 100; // WARN
	});
	nautilus::If(b < a, [&] { r = r + val<int64_t>(k); });
	return r;
}

// The body of an explicit loop is run once: the counter has one value in every iteration
val<int64_t> counterInWhile(val<int64_t> a) {
	val<int64_t> r = a;
	int64_t k = 0;
	nautilus::While([&] { return r < a; },
	                [&] {
		                r = r + val<int64_t>(k);
		                k = k + 1; // WARN
	                });
	return r;
}

// Also in the body of a For, which is a generic lambda here, and read behind the loop
val<int64_t> flagInFor(val<int64_t> a, val<int64_t> b) {
	bool found = false;
	nautilus::For(a, b, [&](auto i) {
		use(i);
		found = true; // WARN
	});
	return found ? a : b;
}

// A lambda with a name, and one that the arm calls
val<int64_t> namedArm(val<int64_t> a, val<int64_t> b) {
	bool large = false;
	auto mark = [&] {
		large = true;
	};
	auto then = [&] {
		mark(); // WARN
	};
	nautilus::If(a < b, then);
	return large ? a : b;
}

// A region or an unrolled loop in an arm belongs to the arm
val<int64_t> regionInArm(val<int64_t> a, val<int64_t> b) {
	bool large = false;
	nautilus::If(a < b, [&] {
		nautilus::region([&] {
			large = true; // WARN
		});
	});
	return large ? a : b;
}

// A nested construct: reported once, in the lambda that contains the inner one
val<int64_t> nestedIfs(val<int64_t> a, val<int64_t> b) {
	bool large = false;
	nautilus::If(a < b, [&] {
		nautilus::If(b < a, [&] {
			large = true; // WARN
		});
	});
	return large ? a : b;
}

// A native branch in a region: the code behind the region is recorded once
val<int64_t> branchInRegion(val<int64_t> a, val<int64_t> b) {
	bool large = false;
	nautilus::region([&] {
		if (a < b) {
			large = true; // WARN
		}
	});
	return large ? a : b;
}
val<int64_t> staticValInRegion(val<int64_t> a, val<int64_t> b) {
	static_val<int> mode = 0;
	nautilus::region([&] {
		if (a < b) {
			mode = 1; // WARN
		}
	});
	return mode == 1 ? a : b;
}

// A native branch in front of a construct: the paths merge where the If begins, and its arm is run once
val<int64_t> branchBeforeIf(val<int64_t> a, val<int64_t> b) {
	bool large = false;
	val<int64_t> r = a;
	const val<bool> condition = b < a;
	if (a < b) {
		large = true; // WARN
	}
	nautilus::If(condition, [&] { r = large ? a : b; });
	return r;
}

// A member outlives the function
class ExplicitOperator {
public:
	void open(val<int64_t> a, val<int64_t> b) {
		nautilus::If(a < b, [&] {
			opened = true; // WARN
		});
	}

private:
	bool opened = false;
};

// Correct: written and read in one arm, or in one iteration
val<int64_t> usedInArmOnly(val<int64_t> a, val<int64_t> b) {
	int64_t k = 0;
	val<int64_t> r = a;
	nautilus::If(a < b, [&] {
		k = 5;
		r = r + val<int64_t>(k);
	});
	nautilus::For(a, b, [&](val<int64_t> i) {
		k = 7;
		r = r + i + val<int64_t>(k);
	});
	return r;
}

// Correct: overwritten behind the construct, and by the next one before it is read
val<int64_t> overwrittenBehindIf(val<int64_t> a, val<int64_t> b) {
	int64_t k = 0;
	val<int64_t> r = a;
	nautilus::If(a < b, [&] { k = 5; });
	nautilus::If(b < a, [&] {
		k = 6;
		r = r + val<int64_t>(k);
	});
	k = 1;
	return r + val<int64_t>(k);
}

// Correct: a variable or a copy of the lambda's own, and a val
val<int64_t> ownVariables(val<int64_t> a, val<int64_t> b) {
	int64_t k = 0;
	val<int64_t> r = a;
	nautilus::If(a < b, [&, k]() mutable {
		k = 5;
		int64_t local = 1;
		local = local + k;
		r = r + val<int64_t>(local);
	});
	nautilus::For(a, b, [&, n = int64_t(0)](val<int64_t> i) mutable {
		n = 3;
		r = r + i + val<int64_t>(n);
	});
	return r + val<int64_t>(k);
}

// Correct: every path runs the body of a region and every iteration of an unrolled loop
val<int64_t> everyPathWrites(val<int64_t> a, val<int64_t> b) {
	int64_t n = 0;
	static_val<int> mode = 0;
	nautilus::region([&] {
		use(a);
		n = 1;
		mode = 1;
	});
	nautilus::StaticFor(0, 3, [&](int i) { n = n + i; });
	return mode == 1 ? a + val<int64_t>(n) : b;
}
