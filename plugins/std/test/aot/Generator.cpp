// Compiles functions that use the plugin ahead of time: twice, with the code that the backend has for them, and with
// calls of all their functions.
#include <cstdio>
#include <exception>
#include <nautilus/Engine.hpp>
#include <nautilus/aot/Emit.hpp>
#include <nautilus/std/atomic.h>
#include <nautilus/std/bit.h>
#include <nautilus/std/cmath.h>
#include <nautilus/std/cstdlib.h>
#include <nautilus/std/cstring.h>
#include <nautilus/std/plugin.hpp>
#include <string>

using namespace nautilus;

namespace {

void emitModule(bool intrinsics, const std::string& name, const char* stem) {
	engine::Options options;
	options.setOption("mlir.enableIntrinsics", intrinsics);
	engine::NautilusEngine engine(options);
	engine.setSymbolNamer(aot::linkSymbolNamer());
	engine.setSymbolResolver(dlSymbolResolver());
	auto module = engine.createModule(name);
#define FUNCTION1(NAME, T)                                                                                             \
	module.registerFunction(#NAME "_" #T, +[](val<T> x) { return nautilus::NAME(x); });
#define FUNCTION2(NAME, T)                                                                                             \
	module.registerFunction(#NAME "_" #T, +[](val<T> x, val<T> y) { return nautilus::NAME(x, y); });
#include "Functions.inc.hpp"
#undef FUNCTION1
#undef FUNCTION2
	module.registerFunction("sin", +[](val<float> x, val<double> y) { return val<double>(nautilus::sin(x)) + nautilus::sin(y); });
	module.registerFunction("add", +[](val<int64_t*> at, val<int64_t> by) { return atomic_ref_fetch_add_seqcst(at, by); });
	module.registerFunction("exchange", +[](val<int32_t*> at, val<int32_t*> expected, val<int32_t> to) {
		return atomic_ref_compare_exchange_strong(at, expected, to);
	});
	module.registerFunction("parse", +[](val<const char*> text) {
		const auto copy = nautilus::malloc(nautilus::strlen(text) + 1);
		nautilus::strcpy(static_cast<val<char*>>(copy), text);
		const auto value = nautilus::strtol(static_cast<val<const char*>>(copy), val<const char**>(nullptr), val<int>(10));
		nautilus::free(copy);
		return value;
	});
	aot::emit(module.compile()).writeTo(stem);
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 3) {
		std::fprintf(stderr, "usage: %s <inline> <calls>\n", argv[0]);
		return 1;
	}
	try {
		emitModule(true, "inlined", argv[1]);
		emitModule(false, "called", argv[2]);
	} catch (const std::exception& e) {
		std::fprintf(stderr, "%s\n", e.what());
		return 1;
	}
	return 0;
}
