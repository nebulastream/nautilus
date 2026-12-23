// Cases of nautilus-traced-branch-tail-collision (nautilus#487) against the real Nautilus headers. Lines that must
// produce a warning end with `// WARN`. The comments say how each case behaved when compiled at host -O2 (at -O0 all
// were correct).
#include <cstdint>
#include <functional>
#include <nautilus/core.hpp>

namespace nautilus::lint::test {

int64_t minusProxy(int64_t a, int64_t b) {
	return a - b;
}
int64_t plusProxy(int64_t a, int64_t b) {
	return a + b;
}

val<int64_t> minus(const val<int64_t>& x, const val<int64_t>& y) {
	val<int64_t> r = x - y;
	return r;
}
val<int64_t> wrapper(const val<int64_t>& x, const val<int64_t>& y) {
	return minus(x, y);
}
__attribute__((noinline)) val<int64_t> noInlineWrapper(const val<int64_t>& x, const val<int64_t>& y) {
	return minus(x, y);
}
val<int64_t> minusCopy(const val<int64_t>& x, const val<int64_t>& y) {
	val<int64_t> r = x - y;
	return r;
}
void minusInto(const val<int64_t*>& out, const val<int64_t>& x, const val<int64_t>& y) {
	*out = x - y;
}

// Wrong
val<int64_t> sameFunction(val<int64_t> a, val<int64_t> b, val<bool> swap) {
	if (swap) {
		return minus(b, a); // WARN
	}
	return minus(a, b);
}

// Wrong
val<int64_t> inlinableWrapper(val<int64_t> a, val<int64_t> b, val<bool> swap) {
	if (swap) {
		return wrapper(b, a); // WARN
	}
	return minus(a, b);
}

// Correct
val<int64_t> noInline(val<int64_t> a, val<int64_t> b, val<bool> swap) {
	if (swap) {
		return noInlineWrapper(b, a);
	}
	return minus(a, b);
}

// Correct
val<int64_t> identicalCopies(val<int64_t> a, val<int64_t> b, val<bool> swap) {
	if (swap) {
		return minusCopy(b, a);
	}
	return minus(a, b);
}

// Wrong
val<int64_t> invokeDifferentFunctions(val<int64_t> a, val<int64_t> b, val<bool> swap) {
	if (swap) {
		return invoke(plusProxy, a, b); // WARN
	}
	return invoke(minusProxy, a, b);
}

// Correct
val<int64_t> differentConstants(val<int64_t> a, val<bool> swap) {
	if (swap) {
		return a + 2;
	}
	return a + 1;
}

// Wrong
val<int64_t> sameClosureDifferentCaptures(val<int64_t> a, val<int64_t> b, val<bool> swap) {
	const auto make = [](const val<int64_t>& x, const val<int64_t>& y) {
		return [&x, &y]() {
			return x - y;
		};
	};
	const auto ab = make(a, b);
	const auto ba = make(b, a);
	if (swap) {
		return ba(); // WARN
	}
	return ab();
}

// Wrong
void voidCalls(val<int64_t*> out, val<int64_t> a, val<int64_t> b, val<bool> swap) {
	if (swap) {
		minusInto(out, b, a); // WARN
	} else {
		minusInto(out, a, b);
	}
}

// Wrong: the first and the last path of a chain
void chainLambda(val<int64_t*> out, val<int64_t> a, val<int64_t> b, val<int64_t> k) {
	const auto write = [&out](const val<int64_t>& x, const val<int64_t>& y) {
		*out = x - y;
	};
	if (k == val<int64_t>(0)) {
		write(b, a); // WARN
	} else if (k == val<int64_t>(1)) {
		*out = a * b;
	} else {
		write(a, b);
	}
}

// Correct: the inputs are declared inside each path
void chainLambdaInputsDeclaredInBranch(val<int64_t*> out, val<int64_t> a, val<int64_t> b, val<int64_t> k) {
	const auto write = [&out](const val<int64_t>& x, const val<int64_t>& y) {
		*out = x - y;
	};
	if (k == val<int64_t>(0)) {
		const val<int64_t> x = b + val<int64_t>(0);
		write(x, a);
	} else if (k == val<int64_t>(1)) {
		*out = a * b;
	} else {
		const val<int64_t> x = a + val<int64_t>(0);
		write(x, b);
	}
}

} // namespace nautilus::lint::test
