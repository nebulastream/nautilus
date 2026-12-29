// Test cases for nautilus-noreturn-in-traced-branch. Every line that must produce a warning ends with `// WARN`.

#include <cstdint>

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

template <typename R, typename... Args>
R invoke(R (*)(Args...), ...);
} // namespace nautilus

using nautilus::val;

[[noreturn]] void fail(const char* message);
struct Error {};

val<int64_t> failOnTracedCondition(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		fail("negative"); // WARN
	}
	return x;
}

val<int64_t> throwInTracedTernary(val<int64_t> x) {
	return x < val<int64_t>(0) ? throw Error {} : x; // WARN
}

// runs when the compiled code runs
val<int64_t> failInsideInvoke(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		nautilus::invoke(+[] { fail("negative"); });
	}
	return x;
}

// a plain C++ condition, also inside a traced branch
val<int64_t> failOnPlainCondition(val<int64_t> x, bool valid) {
	if (x < val<int64_t>(0)) {
		if (!valid) {
			fail("invalid");
		}
	}
	return x;
}
