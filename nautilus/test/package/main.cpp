#include <iostream>
#include <nautilus/Engine.hpp>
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

int main() {
	engine::Options options;
#ifdef WITH_CACHE
	options.setOption("engine.cache.directory", std::string("cache"));
	engine::NautilusEngine engine {cache::createCompiler(options), options};
#else
	engine::NautilusEngine engine {options};
#endif
	auto function = engine.registerFunction(divide);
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
	return function(42, 6) == 7 && thrown ? 0 : 1;
}
