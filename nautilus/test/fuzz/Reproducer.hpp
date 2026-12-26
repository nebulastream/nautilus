#pragma once

#include "Symbols.hpp"
#include "Types.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/tracing/TraceContext.hpp"
#include "nautilus/tracing/nir/NirTrace.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <list>
#include <map>
#include <nautilus/CompilableFunction.hpp>
#include <nautilus/Engine.hpp>
#include <string>
#include <tuple>
#include <type_traits>
#include <variant>
#include <vector>

/// The reproducer of a finding (plan M5.10): the kernel as a pre-SSA NIR image, what tracing it recorded, and the call
/// that disagreed. The playground's MCP server takes the pair as an input (tools/playground/README.md), so a finding is
/// inspected and replayed without the fuzzer and without the C++ that traced it.
///
/// Off unless NAUTILUS_FUZZ_REPRODUCER names the files: the kernel of every peer is traced a second time.
namespace nautilus::fuzz {

/// NAUTILUS_FUZZ_REPRODUCER=<prefix>: a finding leaves `<prefix>.nirimg` and `<prefix>.json`. Empty if it is not set.
inline const std::string& reproducerPrefix() {
	static const std::string prefix = [] {
		const char* env = std::getenv("NAUTILUS_FUZZ_REPRODUCER");
		return std::string(env != nullptr ? env : "");
	}();
	return prefix;
}

/// What one peer was asked: the image and the call, or why there is no image.
struct Reproducer {
	std::string backend; ///< the backend of the playground that runs like the peer
	std::map<std::string, std::string> options;
	std::vector<uint8_t> image;
	std::string unavailable;
	std::string call; ///< the call as JSON: function, arguments and what the oracle expects
};

/// The reproducers of the input being checked, by `backend|config` of the peer.
inline std::map<std::string, Reproducer>& currentReproducers() {
	static thread_local std::map<std::string, Reproducer> reproducers;
	return reproducers;
}

inline std::string jsonQuote(std::string_view text) {
	std::string out = "\"";
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			out += '\\';
			out += c;
		} else if (static_cast<unsigned char>(c) < 0x20) {
			char buffer[8];
			std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
			out += buffer;
		} else {
			out += c;
		}
	}
	return out + "\"";
}

/// A value as the playground reads it: exact, so floats are hexadecimal (formatValue is for people).
template <typename T>
std::string literal(T v) {
	if constexpr (std::is_same_v<T, bool>) {
		return v ? "true" : "false";
	} else if constexpr (std::is_floating_point_v<T>) {
		if (std::isnan(v)) {
			return "nan";
		}
		if (std::isinf(v)) {
			return v < 0 ? "-inf" : "inf";
		}
		char buffer[64];
		std::snprintf(buffer, sizeof(buffer), "%a", static_cast<double>(v));
		return buffer;
	} else {
		return formatValue<T>(v);
	}
}

template <typename T, size_t M>
std::string literalArray(const std::array<T, M>& values) {
	std::string out = "[";
	for (size_t i = 0; i < M; ++i) {
		out += (i == 0 ? "" : ", ") + jsonQuote(literal<T>(values[i]));
	}
	return out + "]";
}

/// The call of the kernel: the shared buffer, then the arguments. @p expected is a result, or, as an array, the buffer
/// a kernel without a result has to leave behind.
template <typename T, size_t M, typename Expected, typename... Args>
std::string callAsJson(const std::array<T, M>& memory, const std::tuple<Args...>& args, const Expected& expected,
                       bool throws) {
	std::string out = "{\"function\": \"execute\", \"args\": [{\"buffer\": \"" + std::string(typeSuffix<T>()) +
	                  "\", \"values\": " + literalArray<T, M>(memory) + "}";
	std::apply([&](const auto&... arg) { ((out += ", " + jsonQuote(literal(arg))), ...); }, args);
	out += "], \"expect\": ";
	if (throws) {
		out += "{\"throws\": \"ArithmeticException\"}";
	} else if constexpr (std::is_same_v<Expected, std::array<T, M>>) {
		out += "{\"buffers\": [" + literalArray<T, M>(expected) + "]}";
	} else {
		out += "{\"result\": " + jsonQuote(literal(expected)) + "}";
	}
	return out + "}";
}

inline std::string optionText(const engine::OptionValue& value) {
	return std::visit(
	    [](const auto& v) -> std::string {
		    using V = std::decay_t<decltype(v)>;
		    if constexpr (std::is_same_v<V, std::string>) {
			    return v;
		    } else {
			    return literal(v);
		    }
	    },
	    value);
}

/// The pre-SSA image of @p kernel under @p options, with the callees named. The tracer is the one the peer uses: the
/// NIR tracer, or for the NIR chain the 0.3 tracer whose trace is mapped to NIR.
template <typename Kernel>
std::vector<uint8_t> preSSAImage(const Kernel& kernel, const engine::Options& options, bool legacyTracer) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", engine::details::createFunctionWrapper(kernel));
	common::Arena arena;
	nir::Module module = legacyTracer
	                         ? tracing::nirtrace::toPreSSA(*tracing::TraceContext::Trace(functions, options, arena))
	                         : tracing::nirtrace::NirTracer::Trace(functions, options, arena).module;
	persist::namePointers(module, [](const void* address) { return CalleeSymbols::instance().name(address); }, false);
	return nir::writeImage(module);
}

/// Writes the files of @p reproducer. @p signature is empty while the peer has not been run yet: a kernel that kills
/// the process leaves the files of the peer that ran it. @p note is for whoever replays it.
inline void writeReproducer(const Reproducer& reproducer, const std::string& signature, const std::string& note = {}) {
	const std::string& prefix = reproducerPrefix();
	const std::string imagePath = prefix + ".nirimg";
	std::ofstream json(prefix + ".json", std::ios::trunc);
	json << "{\n\t\"schema\": 1,\n\t\"finding\": "
	     << jsonQuote(signature.empty() ? "the process ended while this peer ran" : signature) << ",\n";
	if (!note.empty()) {
		json << "\t\"note\": " << jsonQuote(note) << ",\n";
	}
	if (reproducer.image.empty()) {
		std::filesystem::remove(imagePath);
		json << "\t\"unavailable\": " << jsonQuote(reproducer.unavailable) << "\n}\n";
		return;
	}
	std::ofstream image(imagePath, std::ios::binary | std::ios::trunc);
	image.write(reinterpret_cast<const char*>(reproducer.image.data()),
	            static_cast<std::streamsize>(reproducer.image.size()));
	json << "\t\"image\": " << jsonQuote(std::filesystem::path(imagePath).filename().string())
	     << ",\n\t\"backend\": " << jsonQuote(reproducer.backend) << ",\n\t\"options\": {";
	bool first = true;
	for (const auto& [name, value] : reproducer.options) {
		json << (first ? "" : ", ") << jsonQuote(name) << ": " << jsonQuote(value);
		first = false;
	}
	json << "},\n\t\"calls\": [" << reproducer.call << "]\n}\n";
}

/// Keeps the reproducer of the peer @p config for the input being checked, and writes it (see writeReproducer). Called
/// before the peer compiles the kernel, so there is one for a compile that throws as well.
template <typename Config, typename Kernel, typename T, size_t M, typename Expected, typename... Args>
void captureReproducer(const Config& config, bool legacyTracer, const Kernel& kernel, const std::array<T, M>& memory,
                       const std::tuple<Args...>& args, const Expected& expected, bool throws) {
	if (reproducerPrefix().empty()) {
		return;
	}
	engine::Options options;
	if (config.tweak) {
		config.tweak(options);
	}
	Reproducer reproducer;
	reproducer.backend = config.backend;
	const bool chain = config.backend == "nir-tbc" || config.backend == "nir-tbc-jit";
	if (chain || config.backend == "tbc" || config.backend == "tbc-jit") {
		reproducer.backend = "tbc";
		options.setOption("tbc.mode", std::string(config.backend.ends_with("-jit") ? "jit" : "interp"));
	} else if (config.promotes) {
		// tier 0 is a peer of its own, and the peers are checked in order: what is left to disagree is tier 1
#if defined(ENABLE_MLIR_BACKEND)
		reproducer.backend = "mlir";
#elif defined(ENABLE_ASMJIT_BACKEND)
		reproducer.backend = "asmjit";
#else
		reproducer.backend = "cpp";
#endif
	}
	if (config.backend == "interpreter") {
		reproducer.unavailable = "the interpreter runs the C++ of the kernel; it has no trace";
	} else if (legacyTracer && !chain) {
		reproducer.unavailable = "the peer runs the 0.3 pipeline (tracing.nirTracer=false), which has no NIR";
	} else {
		try {
			reproducer.image = preSSAImage(kernel, options, legacyTracer);
			reproducer.call = callAsJson(memory, args, expected, throws);
		} catch (const std::exception& e) {
			const std::string what = e.what();
			reproducer.unavailable = "tracing the kernel failed: " + what.substr(0, what.find('\n'));
		}
	}
	for (const auto& [name, value] : options.setOptions()) {
		if (!name.starts_with("tracing.")) { // these did their work when the image was made
			reproducer.options.emplace(name, optionText(value));
		}
	}
	writeReproducer(reproducer, "");
	currentReproducers()[config.backend + "|" + config.label] = std::move(reproducer);
}

/// Leaves the files of the peer that reported the finding `signature` for `program`.
inline void attachReproducer(const std::string& backend, std::string config, const std::string& signature,
                             const std::string& program) {
	if (reproducerPrefix().empty()) {
		return;
	}
	// the save/load mode checks the same kernel once more under a label of its own
	if (const auto suffix = config.find("+save-load"); suffix != std::string::npos) {
		config.resize(suffix);
	}
	const auto it = currentReproducers().find(backend + "|" + config);
	if (it == currentReproducers().end()) {
		return;
	}
	const bool readsAddress = program.find("(uintptr_t)") != std::string::npos; // Kind::PtrToInt
	writeReproducer(it->second, signature,
	                readsAddress ? "the program computes with the address of its buffer, so what is expected holds for "
	                               "the fuzzer's process only: a mismatch elsewhere does not confirm the finding"
	                             : "");
	std::fprintf(stderr, "reproducer: %s.json%s\n", reproducerPrefix().c_str(),
	             it->second.image.empty() ? (" (no image: " + it->second.unavailable + ")").c_str() : "");
}

/// Removes the files of an input that had no finding.
inline void discardReproducer() {
	if (!reproducerPrefix().empty()) {
		std::filesystem::remove(reproducerPrefix() + ".nirimg");
		std::filesystem::remove(reproducerPrefix() + ".json");
	}
}

} // namespace nautilus::fuzz
