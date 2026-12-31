#pragma once

#include <cstdint>
#include <stdexcept>

/// What the kernels of the module `inlines` call: functions that every program compiles for itself if it uses them, so
/// that nautilus_add_aot_library copies them from the generator.

/// In Generator.cpp only, and not weak: comes along with `tripled`.
__attribute__((noinline)) int64_t onlyInGenerator(int64_t value);

template <class T>
T tripled(T value) {
	return static_cast<T>(onlyInGenerator(value) + value);
}

/// In Generator.cpp only. The initializer of the variable, which no kernel uses, has to stay there.
int64_t tracerAtStart();
template <class T>
int64_t usesTracer = tracerAtStart();

/// LinkedTest.cpp calls it as well, and both have to have the same counter.
inline int64_t nextTicket() {
	static int64_t ticket = 0;
	return ++ticket;
}

inline int64_t notNegative(int64_t value) {
	if (value < 0) {
		throw std::invalid_argument("negative");
	}
	return value;
}
