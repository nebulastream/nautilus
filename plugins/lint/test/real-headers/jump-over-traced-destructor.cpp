// Cases of nautilus-jump-over-traced-destructor against the real Nautilus headers. Lines that must produce a warning
// end with `// WARN`. The comments say how each case behaved when compiled (Nautilus bee5f272, clang 22, mlir and
// asmjit).
#include <cstdint>
#include <nautilus/core.hpp>

namespace nautilus::lint::test {

void releaseProxy(int64_t*) {
}

struct Owned {
	val<int64_t*> ptr;
	explicit Owned(val<int64_t*> p) : ptr(p) {
	}
	~Owned() {
		invoke(releaseProxy, ptr);
	}
};

// Compiled: left the loop after the first iteration
val<int64_t> withBreak(val<int64_t*> data, val<int64_t> n) {
	val<bool> matched = false;
	val<int64_t> visited = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		Owned element {data + i};
		visited = visited + 1;
		matched = matched || (*element.ptr == val<int64_t>(1));
		if (matched) {
			break; // WARN
		}
	}
	return visited;
}

// Compiled: correct
val<int64_t> exitInCondition(val<int64_t*> data, val<int64_t> n) {
	val<bool> matched = false;
	val<int64_t> visited = 0;
	for (val<int64_t> i = 0; i < n && !matched; i = i + 1) {
		Owned element {data + i};
		visited = visited + 1;
		matched = matched || (*element.ptr == val<int64_t>(1));
	}
	return visited;
}

// Compiled: wrong
val<int64_t> returnFromLoop(val<int64_t*> data, val<int64_t> n) {
	val<int64_t> visited = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		Owned element {data + i};
		visited = visited + 1;
		if (*element.ptr == val<int64_t>(1)) {
			return visited; // WARN
		}
	}
	return visited;
}

// Compiled: correct (continue goes where the normal end of the body goes)
val<int64_t> continueInLoop(val<int64_t*> data, val<int64_t> n) {
	val<int64_t> visited = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		Owned element {data + i};
		if (*element.ptr == val<int64_t>(1)) {
			continue;
		}
		visited = visited + 1;
	}
	return visited;
}

// Compiled: correct (no traced destructor)
val<int64_t> breakWithoutDestructor(val<int64_t*> data, val<int64_t> n) {
	val<bool> matched = false;
	val<int64_t> visited = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t*> element = data + i;
		visited = visited + 1;
		matched = matched || (*element == val<int64_t>(1));
		if (matched) {
			break;
		}
	}
	return visited;
}

} // namespace nautilus::lint::test
