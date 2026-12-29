// The caches between processes (docs/plans/nautilus-0.4/08-caching.md): the first process compiles and stores, the next
// ones, with other addresses, find the module before tracing it.
//
// `selftest <dir>` runs the steps as processes of this executable; `cold` and `warm` are the steps.
#include "HostFunctions.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_std.hpp"
#include <cstdio>
#include <filesystem>
#include <spawn.h>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <vector>

extern char** environ;

using namespace nautilus;
using namespace nautilus::engine;

namespace {

int destroyed = 0;

struct Guard {
	int64_t value = 0;
	~Guard() noexcept {
		++destroyed;
	}
};

int64_t checked(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
	return x * 2;
}

int fail(const std::string& message) {
	std::fprintf(stderr, "cache-processes: %s\n", message.c_str());
	return 1;
}

int run(const std::string& directory, bool warm) {
	for (const std::string backend : {"", "tbc", "asmjit", "mlir"}) {
#ifndef ENABLE_TBC_BACKEND
		if (backend == "tbc") {
			continue;
		}
#endif
#ifndef ENABLE_ASMJIT_BACKEND
		if (backend == "asmjit") {
			continue;
		}
#endif
#ifndef ENABLE_MLIR_BACKEND
		if (backend == "mlir") {
			continue;
		}
#endif
		Options options;
		if (!backend.empty()) {
			options.setOption("engine.backend", backend);
		} else {
			// the first process stores the code of tier 1 before it calls the function
			options.setOption("engine.tiered.promotion", std::string("eager"));
		}
		options.setOption("engine.cache.directory", directory + "/" + (backend.empty() ? "tiered" : backend));
		options.setOption("engine.cache.key", std::string("guarded"));
		options.setOption("engine.pointers.buildId", true);
		NautilusEngine engine(cache::createCompiler(options), options);
		testing::nameHostFunctions(engine);
		int traces = 0;
		auto module = engine.createModule();
		module.registerFunction<val<int64_t>(val<int64_t>)>("f", [&traces](val<int64_t> x) -> val<int64_t> {
			++traces;
			val<Guard> guard;
			guard.set(&Guard::value, x);
			return invoke(checked, x) + guard.get(&Guard::value);
		});
		auto compiled = module.compile();
		if ((traces == 0) != warm) {
			return fail("'" + backend + "' traced " + std::to_string(traces) + " times when " +
			            (warm ? "warm" : "cold"));
		}
		compiled.waitForPromotion();
		auto f = compiled.getFunction<int64_t(int64_t)>("f");
		destroyed = 0;
		if (f(4) != 12 || destroyed != 1) {
			return fail("'" + backend + "' gave a wrong result");
		}
		try {
			(void) f(-1);
			return fail("'" + backend + "' did not throw");
		} catch (const std::runtime_error&) {
		}
		if (destroyed != 2) {
			return fail("'" + backend + "' did not run the destructor when an exception passed");
		}
#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
		if (warm && (backend.empty() || backend == "mlir") && !compiled.getStatistics()->contains("artifact.payload")) {
			return fail("'" + backend + "' compiled instead of using the stored code:\n" +
			            compiled.getStatistics()->toString());
		}
#endif
	}
	return 0;
}

int spawn(const std::string& self, const std::string& mode, const std::string& directory) {
	std::vector<char*> argv {const_cast<char*>(self.c_str()), const_cast<char*>(mode.c_str()),
	                         const_cast<char*>(directory.c_str()), nullptr};
	pid_t pid;
	if (::posix_spawn(&pid, self.c_str(), nullptr, nullptr, argv.data(), environ) != 0) {
		return fail("cannot start " + self);
	}
	int status = 0;
	::waitpid(pid, &status, 0);
	return WIFEXITED(status) ? WEXITSTATUS(status) : fail(mode + " ended by a signal");
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 3) {
		return fail("usage: cache-processes selftest|cold|warm <dir>");
	}
	const std::string mode = argv[1];
	const std::string directory = argv[2];
	try {
		if (mode == "selftest") {
			std::filesystem::remove_all(directory);
			for (const auto* step : {"cold", "warm", "warm"}) {
				if (spawn(argv[0], step, directory) != 0) {
					return fail(std::string("the step '") + step + "' failed");
				}
			}
			return 0;
		}
		return run(directory, mode == "warm");
	} catch (const std::exception& e) {
		return fail(e.what());
	}
}
