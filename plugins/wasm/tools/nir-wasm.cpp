// nautilus-nir-wasm: NIR (text or a binary image) to a WebAssembly module.
//
//   nautilus-nir-wasm [options] [file | -]
//
//   -o FILE            write the binary to FILE (default: standard output)
//   --memory64         64-bit addresses (Options::memory64)
//   --import-memory    import memory, stack pointer and table (Options::importMemory)
//   --stack-size=N     the stack of a self-contained module, in bytes
//   --import-module=M  the module name of the imports (default: env)
//   --no-names         leave out the name section
//   --no-interface     leave out the section that the JavaScript library reads
//   --no-inline        import every intrinsic (Options::inlineIntrinsics off)
//   --describe         print the imports and exports instead of the binary
//
// The input is a binary image if it starts with the magic "NIR\0", else text; pre-SSA text is converted first. Exit
// status: 0 success, 1 the module is invalid or cannot be expressed in WebAssembly, 2 usage or I/O error.
#include "WasmLowering.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/wasm/wasm.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

using namespace nautilus;

int main(int argc, char** argv) {
	wasm::Options options;
	std::string path = "-", output;
	bool describe = false;
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "-o" && i + 1 < argc) {
			output = argv[++i];
		} else if (arg == "--memory64") {
			options.memory64 = true;
		} else if (arg == "--import-memory") {
			options.importMemory = true;
		} else if (arg.rfind("--stack-size=", 0) == 0) {
			options.stackSize = static_cast<uint32_t>(std::stoul(arg.substr(13)));
		} else if (arg.rfind("--import-module=", 0) == 0) {
			options.importModule = arg.substr(16);
		} else if (arg == "--no-names") {
			options.names = false;
		} else if (arg == "--no-interface") {
			options.interfaceSection = false;
		} else if (arg == "--no-inline") {
			options.inlineIntrinsics = false;
		} else if (arg == "--describe") {
			describe = true;
		} else if (arg == "-h" || arg == "--help") {
			std::cout << "usage: nautilus-nir-wasm [-o FILE] [--memory64] [--import-memory] [--stack-size=N] "
			             "[--import-module=M] [--no-names] [--no-interface] [--no-inline] [--describe] [file | -]\n";
			return 0;
		} else if (arg.size() > 1 && arg[0] == '-') {
			std::cerr << "unknown option " << arg << "\n";
			return 2;
		} else {
			path = arg;
		}
	}

	std::string input;
	if (path == "-") {
		input.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
	} else {
		std::ifstream in(path, std::ios::binary);
		if (!in) {
			std::cerr << "cannot read " << path << "\n";
			return 2;
		}
		input.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}

	wasm::Module result;
	try {
		if (input.size() >= 4 && input.compare(0, 4, std::string("NIR\0", 4)) == 0) {
			result = wasm::compileImage({reinterpret_cast<const uint8_t*>(input.data()), input.size()}, options);
		} else {
			auto parsed = nir::parse(input);
			if (!parsed.ok()) {
				if (parsed.error) {
					std::cerr << path << ": " << parsed.error->str() << "\n";
				}
				for (const auto& d : parsed.verifierDiagnostics) {
					std::cerr << path << ": " << d.str() << "\n";
				}
				return 1;
			}
			auto module = std::move(*parsed.module);
			if (std::any_of(module.functions.begin(), module.functions.end(),
			                [](const auto& f) { return f.level == static_cast<uint8_t>(nir::Level::PreSSA); })) {
				module = conversion::convert(module);
				const auto diagnostics = nir::verify(module);
				for (const auto& d : diagnostics) {
					std::cerr << path << ": after the conversion: " << d.str() << "\n";
				}
				if (!diagnostics.empty()) {
					return 1;
				}
			}
			result = wasm::detail::prepareAndLower(module, options);
		}
	} catch (const std::exception& e) {
		std::cerr << path << ": " << e.what() << "\n";
		return 1;
	}

	if (describe) {
		std::cout << result.toString();
		return 0;
	}
	if (output.empty()) {
		std::cout.write(reinterpret_cast<const char*>(result.bytes.data()),
		                static_cast<std::streamsize>(result.bytes.size()));
		return std::cout ? 0 : 2;
	}
	std::ofstream out(output, std::ios::binary);
	out.write(reinterpret_cast<const char*>(result.bytes.data()), static_cast<std::streamsize>(result.bytes.size()));
	if (!out) {
		std::cerr << "cannot write " << output << "\n";
		return 2;
	}
	return 0;
}
