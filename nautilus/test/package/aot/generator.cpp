#include <nautilus/Engine.hpp>
#include <nautilus/aot/Emit.hpp>
#if __has_include(<nautilus/std/bit.h>)
#include <nautilus/std/bit.h>
#endif

using namespace nautilus;

val<int64_t> quotient(val<int64_t> a, val<int64_t> b) {
	return a / b;
}

val<uint32_t> width(val<uint32_t> x) {
#if __has_include(<nautilus/std/bit.h>)
	return bit_width(x);
#else
	val<uint32_t> bits = 0;
	while (x != 0) {
		x = x >> 1;
		bits = bits + 1;
	}
	return bits;
#endif
}

/// The program that calls the kernel does not have it, so nautilus_add_aot_library copies it (on Linux only).
template <class T>
T increment(T value) {
	return value + 1;
}

int main(int, char** argv) {
	engine::NautilusEngine engine;
	engine.setSymbolNamer(aot::linkSymbolNamer());
	engine.setSymbolResolver(dlSymbolResolver());
	auto module = engine.createModule("kernels");
	module.registerFunction("quotient", quotient);
	module.registerFunction("width", width);
#ifdef __linux__
	module.registerFunction("next", +[](val<int64_t> x) { return invoke(increment<int64_t>, x); });
#endif
	aot::emit(module.compile()).writeTo(argv[1]);
}
