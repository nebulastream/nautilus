#include <iostream>
#include <nautilus/Engine.hpp>
#include <nautilus/control_flow.hpp>
#include <nautilus/exceptions/ArithmeticException.hpp>
#ifdef WITH_C_API
#include <nautilus/c/engine.h>
#endif
#ifdef WITH_CACHE
#include <nautilus/cache/plugin.hpp>
#endif

using namespace nautilus;

val<int64_t> divide(val<int64_t> a, val<int64_t> b) {
	return a / b;
}

#ifdef ENABLE_IMPLICIT_TRACING
__attribute__((noinline)) void addUpTo(val<int64_t>& x, int64_t n) {
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		x = x + i;
	}
}
// one call instead of two, and a wrong trace, without the compiler flags of the target
__attribute__((noinline)) void addOnEitherSide(val<int64_t>& condition, val<int64_t>& x) {
	if (condition > 10) {
		addUpTo(x, 2);
	} else {
		addUpTo(x, 5);
	}
}
#else
void addOnEitherSide(val<int64_t>& condition, val<int64_t>& x) {
	If(condition > 10, [&] { x = x + 1; }, [&] { x = x + 10; });
}
#endif
val<int64_t> branches(val<int64_t> condition) {
	val<int64_t> x = 0;
	addOnEitherSide(condition, x);
	return x;
}

int main() {
	engine::Options options;
#ifdef WITH_CACHE
	options.setOption("engine.cache.directory", std::string("cache"));
	engine::NautilusEngine engine {cache::createCompiler(options), options};
#else
	engine::NautilusEngine engine {options};
#endif
	auto function = engine.registerFunction(divide);
	auto branching = engine.registerFunction(branches);
	bool thrown = false;
	try {
		function(1, 0);
	} catch (const ArithmeticException&) {
		thrown = true; // an exception type of the library, caught in the application
	}
#ifdef WITH_C_API
	if (nautilus_c_api_version() != NAUTILUS_C_API_VERSION) {
		return 1;
	}
	nautilus_engine_dispose(nautilus_engine_create(nullptr));
#endif
	std::cout << function(42, 6) << " " << thrown << "\n";
	return function(42, 6) == 7 && thrown && branching(1) == 10 && branching(20) == 1 ? 0 : 1;
}
