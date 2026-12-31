// nautilus-aot: compiles a saved module ahead of time (docs/aot.md).
//
//   nautilus-aot MODULE -o FILE.o|FILE.cpp [--header FILE.h] [--prefix=PREFIX] [--cpu=CPU] [--bindings=context|symbols]
//                [--requirements]
//
// MODULE is an image or artifact (`saveModule`, `nautilus_executable_save`), or the text form of a module at the SSA
// level (`.nir`). The output is C++ source if its name ends in .cpp, else an object. The header is FILE.h beside it by
// default. `--requirements` prints what a program that links the object has to provide, one symbol per line: its name,
// and the library or `application`.
//
// Exit status: 0 done, 1 the module cannot be compiled ahead of time, 2 usage or I/O error.
#include "nautilus/ModuleImage.hpp"
#include "nautilus/aot/Emit.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifdef NAUTILUS_AOT_WITH_STD
#include "nautilus/std/plugin.hpp"
#endif
#ifdef NAUTILUS_AOT_WITH_BUILTIN
#include "nautilus/builtin/plugin.hpp"
#endif
#ifdef NAUTILUS_AOT_WITH_SPECIALIZATION
#include "nautilus/specialization/plugin.hpp"
#endif

using namespace nautilus;

namespace {

/// The command line or a file is wrong.
struct UsageError : std::runtime_error {
	using std::runtime_error::runtime_error;
};

struct Arguments {
	std::string module;
	std::filesystem::path object;
	std::filesystem::path header;
	aot::EmitOptions options;
	bool requirements = false;
};

Arguments parseArguments(int argc, char** argv) {
	Arguments result;
	for (int i = 1; i < argc; ++i) {
		const std::string_view arg = argv[i];
		// `--name=value` or `--name value`
		const auto value = [&](std::string_view name) -> std::optional<std::string> {
			if (arg == name) {
				if (++i == argc) {
					throw UsageError(std::string(name) + " needs a value");
				}
				return argv[i];
			}
			if (name.size() > 2 && arg.starts_with(name) && arg.substr(name.size()).starts_with("=")) {
				return std::string(arg.substr(name.size() + 1));
			}
			return std::nullopt;
		};
		if (const auto object = value("-o")) {
			result.object = *object;
		} else if (const auto header = value("--header")) {
			result.header = *header;
		} else if (const auto prefix = value("--prefix")) {
			result.options.prefix = *prefix;
		} else if (const auto cpu = value("--cpu")) {
			result.options.targetCpu = *cpu;
		} else if (const auto bindings = value("--bindings")) {
			if (*bindings != "context" && *bindings != "symbols") {
				throw UsageError("--bindings is context or symbols");
			}
			result.options.bindings =
			    *bindings == "context" ? aot::EmitOptions::Bindings::Context : aot::EmitOptions::Bindings::Symbols;
		} else if (arg == "--requirements") {
			result.requirements = true;
		} else if (arg.starts_with("-") || !result.module.empty()) {
			throw UsageError("unexpected argument " + std::string(arg));
		} else {
			result.module = arg;
		}
	}
	if (result.module.empty() || result.object.empty()) {
		throw UsageError(
		    "usage: nautilus-aot MODULE -o FILE.o|FILE.cpp [--header FILE.h] [--prefix=PREFIX] [--cpu=CPU] "
		    "[--bindings=context|symbols] [--requirements]");
	}
	if (result.header.empty()) {
		result.header = result.object;
		result.header.replace_extension(".h");
	}
	if (result.object.extension() == ".cpp") {
		result.options.output = aot::EmitOptions::Output::Source;
	}
	return result;
}

std::vector<uint8_t> readModule(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	const std::string bytes {std::istreambuf_iterator<char>(in), {}};
	if (!in) {
		throw UsageError("cannot read " + path);
	}
	if (bytes.starts_with("nir ") || path.ends_with(".nir")) {
		auto parsed = nir::parse(bytes);
		if (parsed.error) {
			throw RuntimeException(parsed.error->str());
		}
		return persist::writeModule(*parsed.module, {});
	}
	return {bytes.begin(), bytes.end()};
}

void writeFile(const std::filesystem::path& path, const char* data, size_t size) {
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	out.write(data, static_cast<std::streamsize>(size));
	out.close();
	if (!out) {
		throw UsageError("cannot write " + path.string());
	}
}

} // namespace

int main(int argc, char** argv) {
	std::string module;
	try {
		const auto arguments = parseArguments(argc, argv);
		module = arguments.module + ": ";
		const auto emitted = aot::emit(std::span<const uint8_t>(readModule(arguments.module)), arguments.options);
		if (arguments.options.output == aot::EmitOptions::Output::Source) {
			writeFile(arguments.object, emitted.source.data(), emitted.source.size());
		} else {
			writeFile(arguments.object, reinterpret_cast<const char*>(emitted.object.data()), emitted.object.size());
		}
		writeFile(arguments.header, emitted.header.data(), emitted.header.size());
		if (arguments.requirements) {
			for (const auto& symbol : emitted.requiredSymbols) {
				const auto* provider = symbol.provider == aot::RequiredSymbol::Provider::Runtime
				                           ? symbol.library.c_str()
				                       : symbol.provider == aot::RequiredSymbol::Provider::System ? "system"
				                                                                                  : "application";
				std::printf("%s %s\n", symbol.name.c_str(), provider);
			}
		}
		return 0;
	} catch (const UsageError& e) {
		std::fprintf(stderr, "nautilus-aot: %s\n", e.what());
		return 2;
	} catch (const RuntimeException& e) {
		std::fprintf(stderr, "nautilus-aot: %s%s\n", module.c_str(), std::string(e.message()).c_str());
		return 1;
	} catch (const std::exception& e) {
		std::fprintf(stderr, "nautilus-aot: %s%s\n", module.c_str(), e.what());
		return 1;
	}
}
