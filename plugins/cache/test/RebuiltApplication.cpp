// An application whose traced function changes with the build, under one key (RebuiltApplication.cmake runs its builds on
// one directory). The function has no native calls: nothing in the stored module refers to the build.
//
// application <directory> <factor that is expected> <cache level that is expected> [library with the traced function]
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/val.hpp"
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <string>

using namespace nautilus;

namespace {

using Scale = void (*)(const val<int64_t>&, val<int64_t>&);

void scaleHere(const val<int64_t>& x, val<int64_t>& result) {
	result = x * val<int64_t>(int64_t {FACTOR});
}

} // namespace

int main(int argc, char** argv) {
	if (argc < 4) {
		std::fprintf(stderr, "usage: %s <directory> <factor> <level> [library]\n", argv[0]);
		return 2;
	}
	Scale scale = scaleHere;
	if (argc > 4) {
		void* library = ::dlopen(argv[4], RTLD_NOW);
		scale = library == nullptr ? nullptr : reinterpret_cast<Scale>(::dlsym(library, "scale"));
		if (scale == nullptr) {
			std::fprintf(stderr, "%s\n", ::dlerror());
			return 2;
		}
	}
	engine::Options options;
	options.setOption("engine.cache.directory", std::string(argv[1]));
	options.setOption("engine.cache.key", std::string("query 42"));
	engine::NautilusEngine engine(cache::createCompiler(options), options);
	auto module = engine.createModule();
	module.registerFunction<val<int64_t>(val<int64_t>)>("query", [scale](val<int64_t> x) -> val<int64_t> {
		val<int64_t> result = 0;
		scale(x, result);
		return result;
	});
	auto compiled = module.compile();
	const auto level = std::get<std::string>(*compiled.getStatistics()->find("cache.level"));
	const auto result = compiled.getFunction<int64_t(int64_t)>("query")(10);
	if (result != 10 * std::atoll(argv[2]) || level != argv[3]) {
		std::fprintf(stderr, "query(10) is %lld, the cache level '%s'\n", static_cast<long long>(result),
		             level.c_str());
		return 1;
	}
	return 0;
}
