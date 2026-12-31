// Compiles functions that use the plugin ahead of time.
#include <cstdio>
#include <exception>
#include <nautilus/Engine.hpp>
#include <nautilus/aot/Emit.hpp>
#include <nautilus/builtin/int128/int128.hpp>
#include <nautilus/builtin/plugin.hpp>

using namespace nautilus;

int main(int argc, char** argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <wide>\n", argv[0]);
		return 1;
	}
	try {
		engine::NautilusEngine engine;
		engine.setSymbolNamer(aot::linkSymbolNamer());
		engine.setSymbolResolver(dlSymbolResolver());
		auto module = engine.createModule("wide");
		module.registerFunction(
		    "scale", +[](val<int64_t> x, val<int64_t> by, val<int64_t> divisor) {
			    return static_cast<val<int64_t>>(
			        (val<detail::int128_t>(x) * val<detail::int128_t>(by) / val<detail::int128_t>(divisor)).low());
		    });
		module.registerFunction(
		    "rest", +[](val<int64_t> x, val<int64_t> by, val<int64_t> divisor) {
			    return static_cast<val<int64_t>>(
			        (val<detail::int128_t>(x) * val<detail::int128_t>(by) % val<detail::int128_t>(divisor)).low());
		    });
		aot::emit(module.compile()).writeTo(argv[1]);
	} catch (const std::exception& e) {
		std::fprintf(stderr, "%s\n", e.what());
		return 1;
	}
	return 0;
}
