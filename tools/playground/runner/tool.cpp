// The runner's tool mode: one call of the playground's MCP server (plan M5.10, tools/playground/README.md).
//
//   tool --request=FILE --module=FILE --out=DIR --timeout=SECONDS
//
// The request (see parseRequest) names what to do and on which backends; the module is NIR text, a NIR image, or, for
// `input cpp`, the user's translation unit this program was linked with. Every backend is served by a child
// process of its own, so a module that crashes or does not end on one of them is a result, not the end of the request.
//
// Writes `<out>/result.json` and exits with 0 whenever it could say what happened; `error` of the document or of one
// of its results tells what went wrong.
//
// Nothing in the request or the module is trusted. The container is what confines the code; the checks here are the
// rules of the image format (13-nir-spec.md §8): verified, no raw address, only symbols the runner knows.

#include "../../../nautilus/test/fuzz/Symbols.hpp"
#include "../../nir-run/RawCall.hpp"
#include "manifest.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <bit>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <cxxabi.h>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <nautilus/Engine.hpp>
#include <nautilus/ModuleExplanation.hpp>
#include <nautilus/ModuleImage.hpp>
#include <optional>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

// Implemented by the user's translation unit, or by no_module.cpp in the binary for NIR.
extern void playground_register(nautilus::engine::NautilusModule& m);

namespace {

using namespace nautilus;
using Clock = std::chrono::steady_clock;

/// What went wrong, and in which phase: `request`, `input`, `compile`, `call`, `exception`, `crash` or `timeout`.
struct ToolError : std::runtime_error {
	ToolError(std::string phase, const std::string& message, std::vector<std::string> diagnostics = {})
	    : std::runtime_error(message), phase(std::move(phase)), diagnostics(std::move(diagnostics)) {
	}
	std::string phase;
	std::vector<std::string> diagnostics;
};

// ---- the request --------------------------------------------------------------------------------------------------

struct Buffer {
	std::string type;
	std::vector<std::string> values;
};

struct Argument {
	std::string value;
	std::optional<Buffer> buffer;
};

struct Call {
	std::string function;
	std::vector<Argument> args;
	std::optional<std::string> expectedResult;
	std::optional<std::string> expectedThrow;
	/// The expected contents of the buffer arguments, in order.
	std::vector<std::vector<std::string>> expectedBuffers;
};

struct Request {
	std::string tool;
	std::string input;
	std::vector<std::string> backends;
	std::vector<std::pair<std::string, std::string>> options;
	std::vector<Call> calls;
	std::vector<std::string> stages;
	size_t stageBytes = 65536;
	int compiles = 5;
	int executionMillis = 200;
};

std::vector<std::string> words(const std::string& text) {
	std::istringstream in(text);
	return {std::istream_iterator<std::string>(in), {}};
}

int parseCount(const std::string& text, int max) {
	int value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size() || value < 1 || value > max) {
		throw ToolError("request", "expected a number from 1 to " + std::to_string(max) + ", got '" + text + "'");
	}
	return value;
}

/// One `key value` per line. The server writes it, so anything unknown is an error rather than a default.
Request parseRequest(std::istream& in) {
	Request request;
	std::string line;
	const auto currentCall = [&]() -> Call& {
		if (request.calls.empty()) {
			throw ToolError("request", "an argument or expectation without a call");
		}
		return request.calls.back();
	};
	while (std::getline(in, line)) {
		const auto space = line.find(' ');
		const auto key = line.substr(0, space);
		const auto value = space == std::string::npos ? std::string() : line.substr(space + 1);
		if (key == "tool") {
			request.tool = value;
		} else if (key == "input") {
			request.input = value;
		} else if (key == "backend") {
			request.backends.push_back(value);
		} else if (key == "option") {
			const auto equals = value.find('=');
			if (equals == std::string::npos) {
				throw ToolError("request", "an option without a value");
			}
			request.options.emplace_back(value.substr(0, equals), value.substr(equals + 1));
		} else if (key == "stage") {
			request.stages.push_back(value);
		} else if (key == "stage-bytes") {
			request.stageBytes = static_cast<size_t>(parseCount(value, 1 << 20));
		} else if (key == "compiles") {
			request.compiles = parseCount(value, 100);
		} else if (key == "execution-ms") {
			request.executionMillis = parseCount(value, 5000);
		} else if (key == "call") {
			request.calls.push_back({});
			request.calls.back().function = value;
		} else if (key == "arg") {
			currentCall().args.push_back({value, std::nullopt});
		} else if (key == "arg-buffer") {
			auto values = words(value);
			if (values.empty()) {
				throw ToolError("request", "a buffer without a type");
			}
			Buffer buffer {values.front(), {values.begin() + 1, values.end()}};
			currentCall().args.push_back({"", std::move(buffer)});
		} else if (key == "expect-result") {
			currentCall().expectedResult = value;
		} else if (key == "expect-throws") {
			currentCall().expectedThrow = value;
		} else if (key == "expect-buffer") {
			currentCall().expectedBuffers.push_back(words(value));
		} else {
			throw ToolError("request", "unknown request line '" + key + "'");
		}
	}
	static const std::vector<std::string> tools {"compile", "stages", "run", "benchmark", "explain"};
	if (std::find(tools.begin(), tools.end(), request.tool) == tools.end()) {
		throw ToolError("request", "unknown tool '" + request.tool + "'");
	}
	if (request.input != "cpp" && request.input != "nir" && request.input != "image") {
		throw ToolError("request", "unknown input kind '" + request.input + "'");
	}
	if (request.backends.empty()) {
		throw ToolError("request", "no backend");
	}
	if (request.calls.empty() && request.tool == "run") {
		throw ToolError("request", "nothing to call");
	}
	return request;
}

// ---- values -------------------------------------------------------------------------------------------------------

uint64_t widthMask(unsigned bits) {
	return bits >= 64 ? ~uint64_t {0} : (uint64_t {1} << bits) - 1;
}

[[noreturn]] void badValue(const std::string& text, std::string_view type, const char* why) {
	throw ToolError("request", "'" + text + "' is not a value of type " + std::string(type) + ": " + why);
}

/// The 64-bit slot of an integer literal, decimal or 0x: any value the width holds, signed or unsigned, because the
/// integers of NIR have no sign.
uint64_t parseInteger(const std::string& text, unsigned bits, std::string_view type) {
	const bool negative = text.starts_with("-");
	std::string_view digits = text;
	digits.remove_prefix(negative ? 1 : 0);
	int base = 10;
	if (digits.starts_with("0x") || digits.starts_with("0X")) {
		digits.remove_prefix(2);
		base = 16;
	}
	uint64_t magnitude = 0;
	const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), magnitude, base);
	if (digits.empty() || error == std::errc::invalid_argument || end != digits.data() + digits.size()) {
		badValue(text, type, "expected a decimal or 0x integer");
	}
	const uint64_t limit = negative ? uint64_t {1} << (bits - 1) : widthMask(bits);
	if (error == std::errc::result_out_of_range || magnitude > limit) {
		badValue(text, type, "out of range");
	}
	return (negative ? ~magnitude + 1 : magnitude) & widthMask(bits);
}

template <typename Float, typename Bits>
uint64_t parseFloat(const std::string& text, Float (*convert)(const char*, char**), std::string_view type) {
	char* end = nullptr;
	const Float value = convert(text.c_str(), &end);
	if (text.empty() || std::isspace(static_cast<unsigned char>(text.front())) != 0 || *end != '\0') {
		badValue(text, type, "expected a number, nan, inf or -inf");
	}
	return std::bit_cast<Bits>(value);
}

/// The slot of a scalar literal of type @p type.
uint64_t parseScalar(const std::string& text, nir::TypeId type) {
	const auto name = nir::typeName(type);
	switch (type) {
	case nir::TypeId::Bool:
		if (text != "true" && text != "false") {
			badValue(text, name, "expected true or false");
		}
		return text == "true" ? 1 : 0;
	case nir::TypeId::I8:
	case nir::TypeId::I16:
	case nir::TypeId::I32:
	case nir::TypeId::I64:
		return parseInteger(text, nir::sizeOf(type) * 8, name);
	case nir::TypeId::F32:
		return parseFloat<float, uint32_t>(text, &std::strtof, name);
	case nir::TypeId::F64:
		return parseFloat<double, uint64_t>(text, &std::strtod, name);
	case nir::TypeId::Ptr:
		if (text != "null") {
			badValue(text, name, "a pointer argument is null or a buffer");
		}
		return 0;
	default:
		throw ToolError("call", "a value of type " + std::string(name) + " cannot be passed or returned here");
	}
}

/// @p value as text. @p isSigned decides how an integer reads; NIR itself does not say.
std::string showScalar(uint64_t value, nir::TypeId type, bool isSigned) {
	char text[64];
	switch (type) {
	case nir::TypeId::Bool:
		return (value & 1) != 0 ? "true" : "false";
	case nir::TypeId::F32:
		std::snprintf(text, sizeof(text), "%.9g",
		              static_cast<double>(std::bit_cast<float>(static_cast<uint32_t>(value))));
		return text;
	case nir::TypeId::F64:
		std::snprintf(text, sizeof(text), "%.17g", std::bit_cast<double>(value));
		return text;
	case nir::TypeId::Ptr:
		return value == 0 ? "null" : "non-null";
	default: {
		const unsigned bits = nir::sizeOf(type) * 8;
		value &= widthMask(bits);
		if (isSigned && bits < 64 && ((value >> (bits - 1)) & 1) != 0) {
			value |= ~widthMask(bits);
		}
		return isSigned ? std::to_string(static_cast<int64_t>(value)) : std::to_string(value);
	}
	}
}

/// Equal as the fuzzer means it (valuesEqual in nautilus/test/fuzz/Types.hpp): any NaN equals any NaN and the zeros
/// equal each other.
bool sameValue(uint64_t a, uint64_t b, nir::TypeId type) {
	const auto sameFloat = [](auto x, auto y) {
		return x == y || (std::isnan(x) && std::isnan(y));
	};
	if (type == nir::TypeId::F32) {
		return sameFloat(std::bit_cast<float>(static_cast<uint32_t>(a)),
		                 std::bit_cast<float>(static_cast<uint32_t>(b)));
	}
	if (type == nir::TypeId::F64) {
		return sameFloat(std::bit_cast<double>(a), std::bit_cast<double>(b));
	}
	const auto mask = type == nir::TypeId::Bool ? 1 : widthMask(nir::sizeOf(type) * 8);
	return (a & mask) == (b & mask);
}

/// The element type of a buffer: a NIR type, and whether its integers are shown signed.
std::pair<nir::TypeId, bool> elementType(const std::string& name) {
	static const std::map<std::string, std::pair<nir::TypeId, bool>> types {
	    {"i8", {nir::TypeId::I8, true}},    {"i16", {nir::TypeId::I16, true}},  {"i32", {nir::TypeId::I32, true}},
	    {"i64", {nir::TypeId::I64, true}},  {"u8", {nir::TypeId::I8, false}},   {"u16", {nir::TypeId::I16, false}},
	    {"u32", {nir::TypeId::I32, false}}, {"u64", {nir::TypeId::I64, false}}, {"f32", {nir::TypeId::F32, true}},
	    {"f64", {nir::TypeId::F64, true}},  {"bool", {nir::TypeId::Bool, true}}};
	const auto it = types.find(name);
	if (it == types.end()) {
		throw ToolError("request", "unknown buffer type '" + name + "'");
	}
	return it->second;
}

/// The memory of a buffer argument, aligned as any scalar needs it.
class CallBuffer {
public:
	explicit CallBuffer(const Buffer& buffer) : count_(buffer.values.size()) {
		std::tie(type_, isSigned_) = elementType(buffer.type);
		storage_.resize((count_ * size() + sizeof(uint64_t) - 1) / sizeof(uint64_t) + 1);
		for (size_t i = 0; i < count_; ++i) {
			const auto value = parseScalar(buffer.values[i], type_);
			std::memcpy(bytes() + i * size(), &value, size());
		}
	}
	[[nodiscard]] uint64_t address() {
		return reinterpret_cast<uint64_t>(storage_.data());
	}
	[[nodiscard]] std::string toJson() {
		std::string out = "[";
		for (size_t i = 0; i < count_; ++i) {
			out += (i == 0 ? "\"" : ",\"") + showScalar(at(i), type_, isSigned_) + "\"";
		}
		return out + "]";
	}
	/// The first element that is not what was expected.
	[[nodiscard]] std::optional<std::string> mismatch(const std::vector<std::string>& expected) {
		if (expected.size() != count_) {
			throw ToolError("request", "the expected buffer has another size than the argument");
		}
		for (size_t i = 0; i < count_; ++i) {
			const auto wanted = parseScalar(expected[i], type_);
			if (!sameValue(at(i), wanted, type_)) {
				return "element " + std::to_string(i) + ": expected " + showScalar(wanted, type_, isSigned_) +
				       ", got " + showScalar(at(i), type_, isSigned_);
			}
		}
		return std::nullopt;
	}

private:
	[[nodiscard]] std::byte* bytes() {
		return reinterpret_cast<std::byte*>(storage_.data());
	}
	[[nodiscard]] size_t size() const {
		return nir::sizeOf(type_);
	}
	[[nodiscard]] uint64_t at(size_t i) {
		uint64_t value = 0;
		std::memcpy(&value, bytes() + i * size(), size());
		return value;
	}
	nir::TypeId type_ = nir::TypeId::I8;
	bool isSigned_ = true;
	size_t count_;
	std::vector<uint64_t> storage_;
};

// ---- JSON ---------------------------------------------------------------------------------------------------------

std::string quote(std::string_view text) {
	return "\"" + playground::jsonEscape(text) + "\"";
}

/// The members of an object, in order.
class Object {
public:
	Object& raw(std::string_view key, const std::string& json) {
		text_ += (text_.empty() ? "" : ",") + quote(key) + ":" + json;
		return *this;
	}
	Object& text(std::string_view key, std::string_view value) {
		return raw(key, quote(value));
	}
	Object& number(std::string_view key, double value) {
		char buffer[32];
		std::snprintf(buffer, sizeof(buffer), "%.6g", value);
		return raw(key, buffer);
	}
	[[nodiscard]] std::string str() const {
		return "{" + text_ + "}";
	}

private:
	std::string text_;
};

template <typename Range, typename Render>
std::string array(const Range& range, Render&& render) {
	std::string out;
	for (const auto& element : range) {
		out += (out.empty() ? "" : ",") + render(element);
	}
	return "[" + out + "]";
}

std::string errorJson(const ToolError& error) {
	Object object;
	object.text("phase", error.phase).text("message", error.what());
	if (!error.diagnostics.empty()) {
		object.raw("diagnostics", array(error.diagnostics, quote));
	}
	return object.str();
}

// ---- the input ----------------------------------------------------------------------------------------------------

struct Input {
	std::string kind;
	std::string bytes;
	/// The checked module; null for C++.
	std::shared_ptr<const nir::Module> module;
	bool preSSA = false;
};

std::vector<std::string> describe(const std::vector<nir::Diagnostic>& diagnostics, const nir::Module* module) {
	std::vector<std::string> result;
	for (const auto& d : diagnostics) {
		const bool named = module != nullptr && d.function < module->functions.size();
		result.push_back(d.str(named ? module->name(module->functions[d.function].nameId) : std::string_view {}));
	}
	return result;
}

/// Why pointer @p index of @p module is not allowed, empty if it is: the module comes from another process, so an
/// address means nothing here, and code is reached only through a name the runner offers.
std::string checkPointer(const nir::Module& module, uint32_t index) {
	const auto& pointer = module.pointers[index];
	switch (static_cast<nir::PointerMode>(pointer.mode)) {
	case nir::PointerMode::ProcessLocal:
		return "a raw address of another process";
	case nir::PointerMode::PortableBuildId:
		return "an address in a library of another process (build id)";
	case nir::PointerMode::PortableByName:
		break;
	}
	const auto name = module.name(pointer.nameId);
	return fuzz::CalleeSymbols::instance().find(name) != nullptr
	           ? ""
	           : "the symbol '" + std::string(name) + "', which the runner does not have";
}

Input openInput(const Request& request, const std::string& path) {
	Input input;
	input.kind = request.input;
	if (input.kind == "cpp") {
		return input;
	}
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		throw ToolError("input", "the module cannot be read");
	}
	input.bytes.assign(std::istreambuf_iterator<char>(file), {});
	std::optional<nir::Module> module;
	if (input.kind == "nir") {
		auto parsed = nir::parse(input.bytes);
		if (parsed.error) {
			throw ToolError("input", "the NIR text does not parse", {parsed.error->str()});
		}
		if (!parsed.ok()) {
			throw ToolError("input", "the verifier rejects the module",
			                describe(parsed.verifierDiagnostics, parsed.module ? &*parsed.module : nullptr));
		}
		module = std::move(parsed.module);
		// The parser takes an address for one of this process, which is right for a tool that prints and reads its own
		// modules. Here the text comes from elsewhere: it gets the check that an image gets.
		if (module->module.processToken != 0) {
			throw ToolError("input", "NIR-L014: the module holds raw addresses or values of the process that wrote it");
		}
	} else {
		nir::LoadOptions options;
		options.limits.totalSize = 16u << 20;
		options.limits.dataBytes = 16u << 20;
		options.allowPreSSA = true;
		options.resolvePointer = checkPointer;
		auto loaded =
		    nir::loadImage({reinterpret_cast<const uint8_t*>(input.bytes.data()), input.bytes.size()}, options);
		if (!loaded.ok()) {
			throw ToolError("input", loaded.error->str(), describe(loaded.error->verifierDiagnostics, nullptr));
		}
		module = std::move(loaded.module);
	}
	for (uint32_t i = 0; i < module->pointers.size(); ++i) {
		if (const auto why = checkPointer(*module, i); !why.empty()) {
			throw ToolError("input", "the module refers to " + why);
		}
	}
	if (!module->imports.empty()) {
		throw ToolError("input", "the module imports from other modules; bundle them (saveModule does)");
	}
	input.preSSA = std::any_of(module->functions.begin(), module->functions.end(),
	                           [](const auto& f) { return f.level == static_cast<uint8_t>(nir::Level::PreSSA); });
	input.module = std::make_shared<const nir::Module>(std::move(*module));
	return input;
}

// ---- compiling ----------------------------------------------------------------------------------------------------

engine::Options engineOptions(const Request& request, const std::string& backend) {
	engine::Options options;
	// the runner has no GPU; `auto` would be an error for a module with kernels
	options.setOption("gpu.device", std::string("cpu"));
	// set below, or what makes the answer the one that was asked for
	static const std::vector<std::string_view> reserved {"engine.backend",         "engine.Compilation",
	                                                     "engine.compilation",     "engine.logStatistics",
	                                                     "mlir.eager_compilation", "tracing.nirAttributesFile"};
	for (const auto& [name, text] : request.options) {
		const auto& registry = optionRegistry();
		const auto spec = std::find_if(registry.begin(), registry.end(), [&](const auto& s) { return s.name == name; });
		if (spec == registry.end()) {
			throw ToolError("request", "unknown option '" + name + "' (docs/options.md lists the options)");
		}
		if (std::find(reserved.begin(), reserved.end(), name) != reserved.end() || name.starts_with("engine.tiered.") ||
		    name.starts_with("dump.")) {
			throw ToolError("request", "the option '" + name + "' is set by the playground");
		}
		try {
			std::visit(
			    [&, &name = name](const auto& value) {
				    if constexpr (std::is_same_v<std::decay_t<decltype(value)>, int64_t>) {
					    if (value < INT32_MIN || value > INT32_MAX) {
						    throw std::invalid_argument("out of range");
					    }
					    options.setOption(name, static_cast<int>(value));
				    } else {
					    options.setOption(name, value);
				    }
			    },
			    parseOptionValue(*spec, text));
		} catch (const std::invalid_argument& e) {
			throw ToolError("request", "the option '" + name + "' does not take '" + text + "': " + e.what());
		}
	}
	const bool gpu = backend == "cuda" || backend == "metal";
	if (gpu) {
		if (request.tool == "run" || request.tool == "benchmark") {
			throw ToolError("request", "the runner has no GPU: '" + backend + "' only generates code");
		}
		options.setOption("gpu.device", backend);
		options.setOption("gpu.codegenOnly", true);
	}
	options.setOption("engine.backend", gpu ? std::string("cpp") : backend);
	// one compile, finished when compile() returns
	options.setOption("engine.tiered.backgroundPromotion", false);
	options.setOption("mlir.eager_compilation", true);
	options.setOption("tracing.verifyNir", true);
	options.setOption("ir.verifyAfterEachPass", true);
	if (request.tool == "stages") {
		options.setOption("dump.all", true);
	}
	return options;
}

engine::CompiledModule compileInput(engine::NautilusEngine& engine, const Input& input) {
	if (input.kind == "cpp") {
		auto module = engine.createModule();
		playground_register(module);
		return module.compile();
	}
	if (!input.preSSA) {
		// the path of a user's loadModule, with its checks
		if (input.kind == "image") {
			return loadModule(engine, {reinterpret_cast<const uint8_t*>(input.bytes.data()), input.bytes.size()});
		}
		return loadModule(engine, persist::writeModule(*input.module, {}));
	}
	const auto options = engine.createModule().getOptions();
	persist::checkEnvironment(*input.module, options, true);
	auto state = std::make_shared<engine::details::ModuleState>();
	engine.getCompiler().compileRecorded(input.module, options, state);
	return engine::CompiledModule(state);
}

std::unique_ptr<engine::NautilusEngine> makeEngine(const engine::Options& options, const std::string& backend) {
	const auto name = options.getOptionOrDefault<std::string>("engine.backend", backend);
	if (!compiler::CompilationBackendRegistry::getInstance()->hasBackend(name)) {
		throw ToolError("request", "this runner was built without the backend '" + name + "'");
	}
	auto engine = std::make_unique<engine::NautilusEngine>(options);
	engine->setSymbolResolver([](std::string_view symbol) { return fuzz::CalleeSymbols::instance().find(symbol); });
	return engine;
}

std::string demangle(const char* name) {
	int status = 0;
	const std::unique_ptr<char, void (*)(void*)> text(abi::__cxa_demangle(name, nullptr, nullptr, &status), &std::free);
	return status == 0 ? text.get() : name;
}

struct Thrown {
	std::string type;
	std::string message;
};

/// What @p e says, without the native stack trace that RuntimeException appends: those are frames of the runner.
std::string messageOf(const std::exception& e) {
	const std::string text = e.what();
	const auto message = text.substr(0, text.find("Stack trace (most recent call last)"));
	return message.empty() ? text : message;
}

Thrown currentException() {
	try {
		throw;
	} catch (const ArithmeticException& e) {
		return {"ArithmeticException", messageOf(e)};
	} catch (const std::exception& e) {
		return {demangle(typeid(e).name()), messageOf(e)};
	} catch (...) {
		const auto* type = abi::__cxa_current_exception_type();
		return {type != nullptr ? demangle(type->name()) : "unknown", ""};
	}
}

/// Compiles, and reports whatever the pipeline throws as an error of the phase `compile`.
engine::CompiledModule compileOrFail(engine::NautilusEngine& engine, const Input& input) {
	try {
		return compileInput(engine, input);
	} catch (...) {
		const auto thrown = currentException();
		throw ToolError("compile", thrown.message.empty() ? thrown.type : thrown.message);
	}
}

// ---- calling ------------------------------------------------------------------------------------------------------

/// A compiled function with its arguments in place.
class PreparedCall {
public:
	PreparedCall(const engine::CompiledModule& compiled, const Call& call) : call_(call) {
		const auto state = compiled.getState();
		if (state->persistence == nullptr || state->persistence->module == nullptr) {
			throw ToolError("call", "the module kept no NIR, so its signatures are unknown");
		}
		module_ = state->persistence->module;
		{
			const std::shared_lock<std::shared_mutex> lock(state->mutex);
			executable_ = state->executable;
		}
		std::string names;
		for (const auto& function : module_->functions) {
			if (function.visibility != static_cast<uint8_t>(nir::Visibility::Exported)) {
				continue;
			}
			names += (names.empty() ? "" : ", ") + std::string(module_->name(function.nameId));
			if (module_->name(function.nameId) == call.function) {
				signature_ = &module_->signatures[function.signature];
			}
		}
		if (signature_ == nullptr) {
			throw ToolError("call", "the module exports no function '" + call.function + "' (it has: " + names + ")");
		}
		if (signature_->paramCount != call.args.size()) {
			throw ToolError("call", "'" + call.function + "' takes " + std::to_string(signature_->paramCount) +
			                            " arguments, " + std::to_string(call.args.size()) + " were given");
		}
		buffers_.reserve(call.args.size());
		for (uint32_t i = 0; i < signature_->paramCount; ++i) {
			const auto type = nir::typeOf(module_->paramType(*signature_, i));
			const auto& arg = call.args[i];
			if (arg.buffer) {
				if (type != nir::TypeId::Ptr) {
					throw ToolError("call", "argument " + std::to_string(i) + " is a buffer, the parameter is a " +
					                            std::string(nir::typeName(type)));
				}
				args_.push_back(buffers_.emplace_back(*arg.buffer).address());
			} else {
				args_.push_back(parseScalar(arg.value, type));
			}
		}
		if (call.expectedBuffers.size() > buffers_.size()) {
			throw ToolError("request", "more expected buffers than buffer arguments");
		}
		if (call.expectedResult && resultType() == nir::TypeId::Void) {
			throw ToolError("request", "'" + call.function + "' has no result to compare");
		}
		captures_ = executable_->getExceptionPropagationMode(call.function) ==
		            compiler::ExceptionPropagationMode::CapturedHostRethrow;
		invocable_ = executable_->getGenericInvocable(call.function);
		if (invocable_ == nullptr) {
			pointer_ =
			    executable_->hasInvocableFunctionPtr() ? executable_->getInvocableFunctionPtr(call.function) : nullptr;
			if (pointer_ == nullptr) {
				throw ToolError("call", "the backend offers no way to call '" + call.function + "'");
			}
		}
	}

	[[nodiscard]] nir::TypeId resultType() const {
		return nir::typeOf(signature_->result);
	}

	/// Calls once; an exception of the function leaves this function.
	uint64_t operator()() {
		uint64_t result = 0;
		compiler::ExceptionFrameScope scope(captures_);
		if (invocable_ != nullptr) {
			if (!invocable_->invokeRaw(args_.data(), args_.size(), &result)) {
				throw ToolError("call", "the backend cannot call a function of this signature");
			}
		} else {
			result = tools::callNativeUnwinding(pointer_, *module_, *signature_, args_);
		}
		if (scope.pending()) {
			std::rethrow_exception(scope.pending());
		}
		return result;
	}

	/// Calls once and describes what happened. @p failed is set for an exception nobody expected.
	std::string run(bool& failed) {
		Object object;
		object.text("function", call_.function);
		std::string mismatch;
		std::optional<Thrown> thrown;
		uint64_t result = 0;
		try {
			result = (*this)();
		} catch (const ToolError&) {
			throw;
		} catch (...) {
			thrown = currentException();
		}
		if (thrown) {
			object.raw("exception", Object().text("type", thrown->type).text("message", thrown->message).str());
			if (!call_.expectedThrow) {
				failed = true;
				mismatch = "unexpected exception " + thrown->type;
			} else if (*call_.expectedThrow != "any" && *call_.expectedThrow != thrown->type) {
				mismatch = "expected " + *call_.expectedThrow + ", got " + thrown->type;
			}
		} else {
			const auto type = resultType();
			if (type != nir::TypeId::Void) {
				const bool isSigned = nir::extKindOf(signature_->result) != nir::ExtKind::Zext;
				char bits[24];
				std::snprintf(bits, sizeof(bits), "0x%llx",
				              static_cast<unsigned long long>(
				                  result & widthMask(type == nir::TypeId::Bool ? 1 : nir::sizeOf(type) * 8)));
				Object value;
				value.text("type", nir::typeName(type)).text("value", showScalar(result, type, isSigned));
				if (type != nir::TypeId::Ptr) { // an address says nothing outside of the container
					value.text("bits", bits);
				}
				object.raw("result", value.str());
				if (call_.expectedResult) {
					const auto wanted = parseScalar(*call_.expectedResult, type);
					if (!sameValue(result, wanted, type)) {
						mismatch = "expected " + showScalar(wanted, type, isSigned) + ", got " +
						           showScalar(result, type, isSigned);
					}
				}
			}
			if (call_.expectedThrow) {
				mismatch = "expected an exception (" + *call_.expectedThrow + "), the function returned";
			}
		}
		if (!buffers_.empty()) {
			std::string contents;
			for (size_t i = 0; i < buffers_.size(); ++i) {
				contents += (contents.empty() ? "" : ",") + buffers_[i].toJson();
				if (!thrown && mismatch.empty() && i < call_.expectedBuffers.size()) {
					if (const auto difference = buffers_[i].mismatch(call_.expectedBuffers[i])) {
						mismatch = "buffer " + std::to_string(i) + ", " + *difference;
					}
				}
			}
			object.raw("buffers", "[" + contents + "]");
		}
		if (call_.expectedResult || call_.expectedThrow || !call_.expectedBuffers.empty()) {
			object.raw("matches", mismatch.empty() ? "true" : "false");
			if (!mismatch.empty()) {
				object.text("mismatch", mismatch);
			}
		}
		return object.str();
	}

private:
	const Call& call_;
	std::shared_ptr<const nir::Module> module_;
	std::shared_ptr<compiler::Executable> executable_;
	const nir::SignatureRecord* signature_ = nullptr;
	std::vector<CallBuffer> buffers_;
	std::vector<uint64_t> args_;
	std::unique_ptr<compiler::Executable::GenericInvocable> invocable_;
	void* pointer_ = nullptr;
	bool captures_ = false;
};

// ---- the tools ----------------------------------------------------------------------------------------------------

std::string functionsJson(const engine::CompiledModule& compiled) {
	if (compiled.getState()->persistence == nullptr) {
		return "[]";
	}
	const auto info = inspectModule(persist::writeModule(*compiled.getState()->persistence->module, {}));
	return array(info.functions, [](const auto& f) {
		return Object()
		    .text("name", f.name)
		    .text("signature", f.signatureText)
		    .raw("exported", f.exported ? "true" : "false")
		    .str();
	});
}

double median(std::vector<double> values) {
	std::sort(values.begin(), values.end());
	return values[values.size() / 2];
}

std::string samplesJson(const std::vector<double>& samples) {
	return Object()
	    .number("min", *std::min_element(samples.begin(), samples.end()))
	    .number("median", median(samples))
	    .number("max", *std::max_element(samples.begin(), samples.end()))
	    .str();
}

/// Times @p call: the iterations of a sample are doubled until it takes long enough to measure, then five samples.
/// The arguments, buffers included, are those the previous iteration left behind.
std::string measure(PreparedCall& call, int budgetMillis) {
	const auto time = [&](uint64_t iterations) {
		const auto start = Clock::now();
		for (uint64_t i = 0; i < iterations; ++i) {
			(void) call();
		}
		return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
	};
	constexpr int SAMPLES = 5;
	const double target = budgetMillis * 1e6 / (SAMPLES + 1);
	uint64_t iterations = 1;
	double elapsed = time(iterations);
	while (elapsed < target / 2) {
		iterations *= 2;
		elapsed = time(iterations);
	}
	std::vector<double> samples;
	for (int i = 0; i < SAMPLES; ++i) {
		samples.push_back(time(iterations) / static_cast<double>(iterations));
	}
	return Object()
	    .raw("nsPerCall", samplesJson(samples))
	    .raw("iterations", std::to_string(iterations))
	    .raw("samples", std::to_string(SAMPLES))
	    .str();
}

void benchmark(const Request& request, const Input& input, const engine::Options& options, const std::string& backend,
               Object& result) {
	std::vector<double> millis;
	std::unique_ptr<engine::NautilusEngine> engine;
	std::optional<engine::CompiledModule> compiled;
	for (int i = 0; i < request.compiles; ++i) {
		// an engine of its own for every compile, so none finds what an earlier one left in a cache
		compiled.reset();
		engine = makeEngine(options, backend);
		const auto start = Clock::now();
		compiled.emplace(compileOrFail(*engine, input));
		millis.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
	}
	result.raw("compileMs", Object()
	                            .number("first", millis.front())
	                            .number("min", *std::min_element(millis.begin(), millis.end()))
	                            .number("median", median(millis))
	                            .raw("samples", std::to_string(millis.size()))
	                            .str());
	if (const auto statistics = compiled->getStatistics()) {
		result.raw("statistics", statistics->toJson());
	}
	std::string calls;
	for (const auto& call : request.calls) {
		std::cerr << "[playground] timing " << call.function << " on " << backend << std::endl;
		PreparedCall prepared(*compiled, call);
		std::string measured;
		try {
			measured = measure(prepared, request.executionMillis);
		} catch (const ToolError&) {
			throw;
		} catch (...) {
			const auto thrown = currentException();
			throw ToolError("exception", call.function + " threw " + thrown.type + ": " + thrown.message);
		}
		calls += (calls.empty() ? "" : ",") + Object().text("function", call.function).raw("execution", measured).str();
	}
	if (!calls.empty()) {
		result.raw("calls", "[" + calls + "]");
	}
}

std::string stagesJson(const Request& request) {
	std::string out;
	for (auto& stage : playground::collectStages()) {
		if (!request.stages.empty() &&
		    std::none_of(request.stages.begin(), request.stages.end(),
		                 [&](const auto& wanted) { return stage.key.find(wanted) != std::string::npos; })) {
			continue;
		}
		const auto size = stage.text.size();
		if (size > request.stageBytes) {
			stage.text.resize(request.stageBytes);
			stage.truncated = true;
		}
		out += (out.empty() ? "" : ",") + Object()
		                                      .text("key", stage.key)
		                                      .text("title", stage.title)
		                                      .text("phase", stage.phase)
		                                      .text("ext", stage.ext)
		                                      .raw("truncated", stage.truncated ? "true" : "false")
		                                      .text("text", stage.text)
		                                      .str();
	}
	return "[" + out + "]";
}

/// Everything about one backend, as the members of its result.
void serveBackend(const Request& request, const Input& input, const std::string& backend, Object& result) {
	const auto options = engineOptions(request, backend);
	if (request.tool == "benchmark") {
		benchmark(request, input, options, backend, result);
		return;
	}
	std::cerr << "[playground] compiling with " << backend << std::endl;
	const auto engine = makeEngine(options, backend);
	std::optional<engine::CompiledModule> compiled;
	try {
		compiled.emplace(compileOrFail(*engine, input));
	} catch (const ToolError&) {
		if (request.tool == "stages") { // the stages up to the failure are what explains it
			result.raw("stages", stagesJson(request));
		}
		throw;
	}
	result.raw("functions", functionsJson(*compiled));
	if (request.tool == "compile") {
		if (const auto statistics = compiled->getStatistics()) {
			result.raw("statistics", statistics->toJson());
		}
	} else if (request.tool == "stages") {
		result.raw("stages", stagesJson(request));
	} else if (request.tool == "explain") {
		const auto explanation = compiled->explain();
		result.raw("explanation", explanation.toJson()).text("report", explanation.toString());
	} else {
		bool failed = false;
		std::string calls;
		for (const auto& call : request.calls) {
			std::cerr << "[playground] calling " << call.function << " on " << backend << std::endl;
			calls += (calls.empty() ? "" : ",") + PreparedCall(*compiled, call).run(failed);
		}
		result.raw("calls", "[" + calls + "]");
		if (failed) {
			result.raw("error", errorJson({"exception", "a function threw an exception that was not expected"}));
		}
	}
}

// ---- the processes ------------------------------------------------------------------------------------------------

/// Serves @p backend in a child process and returns its result. The child has a directory of its own for temporary
/// files, which is where the dumps land.
std::string serveInChild(const Request& request, const Input& input, const std::string& backend, size_t index,
                         std::chrono::milliseconds limit) {
	const auto directory = std::filesystem::temp_directory_path() / ("backend-" + std::to_string(index));
	std::filesystem::create_directories(directory);
	const auto path = directory / "result.json";
	std::cout.flush();
	std::cerr.flush();
	const auto child = fork();
	if (child < 0) {
		throw ToolError("internal", "cannot start a process");
	}
	if (child == 0) {
		setenv("TMPDIR", directory.c_str(), 1);
		Object result;
		result.text("backend", backend);
		try {
			serveBackend(request, input, backend, result);
		} catch (const ToolError& error) {
			result.raw("error", errorJson(error));
		} catch (const std::exception& error) {
			result.raw("error", errorJson({"internal", error.what()}));
		}
		std::ofstream(path, std::ios::binary | std::ios::trunc) << result.str();
		std::cout.flush();
		std::fflush(nullptr);
		_exit(0); // the destructors of the module's globals are not part of the answer
	}
	const auto failure = [&](const char* phase, const std::string& message) {
		return Object().text("backend", backend).raw("error", errorJson({phase, message})).str();
	};
	const auto deadline = Clock::now() + limit;
	int status = 0;
	for (;;) {
		const auto done = waitpid(child, &status, WNOHANG);
		if (done == child) {
			break;
		}
		if (done < 0 && errno != EINTR) {
			throw ToolError("internal", "lost the process of the backend");
		}
		if (Clock::now() >= deadline) {
			kill(child, SIGKILL);
			waitpid(child, &status, 0);
			return failure("timeout", "did not finish within " + std::to_string(limit.count()) + " ms");
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	if (WIFSIGNALED(status)) {
		const int signal = WTERMSIG(status);
		return failure("crash", "the process was killed by signal " + std::to_string(signal) + " (" +
		                            strsignal(signal) + ")" +
		                            (signal == SIGKILL ? ", probably because it ran out of memory" : ""));
	}
	std::ifstream file(path, std::ios::binary);
	std::string result {std::istreambuf_iterator<char>(file), {}};
	if (WEXITSTATUS(status) != 0 || result.empty()) {
		return failure("crash", "the process ended with status " + std::to_string(WEXITSTATUS(status)) +
		                            " before it had a result");
	}
	return result;
}

std::string serve(const std::string& requestPath, const std::string& modulePath, std::chrono::seconds limit) {
	const auto deadline = Clock::now() + limit;
	Object document;
	document.raw("schema", "1");
	try {
		std::ifstream file(requestPath);
		const auto request = parseRequest(file);
		document.text("tool", request.tool);
		const auto input = openInput(request, modulePath);
		document.text("input", input.kind == "cpp" ? "cpp" : input.preSSA ? "pre-ssa" : "ssa");
		std::string results;
		for (size_t i = 0; i < request.backends.size(); ++i) {
			// what is left, shared by the backends that are left: one that hangs does not take the others with it
			const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
			const auto share = std::max<std::chrono::milliseconds>(
			    left / static_cast<int64_t>(request.backends.size() - i), std::chrono::milliseconds(100));
			results += (i == 0 ? "" : ",") + serveInChild(request, input, request.backends[i], i, share);
		}
		document.raw("results", "[" + results + "]");
	} catch (const ToolError& error) {
		document.raw("error", errorJson(error));
	} catch (const std::exception& error) {
		document.raw("error", errorJson({"internal", error.what()}));
	}
	return document.str();
}

} // namespace

int main(int argc, char** argv) {
	std::string request, module, out;
	int timeout = 20;
	for (int i = 1; i < argc; ++i) {
		const std::string_view arg = argv[i];
		if (arg.starts_with("--request=")) {
			request = arg.substr(10);
		} else if (arg.starts_with("--module=")) {
			module = arg.substr(9);
		} else if (arg.starts_with("--out=")) {
			out = arg.substr(6);
		} else if (arg.starts_with("--timeout=")) {
			timeout = std::max(1, std::atoi(argv[i] + 10));
		} else {
			std::cerr << "unknown argument: " << arg << "\n";
			return 2;
		}
	}
	const auto document = serve(request, module, std::chrono::seconds(timeout));
	std::ofstream file(out + "/result.json", std::ios::binary | std::ios::trunc);
	file << document << "\n";
	return file.flush() ? 0 : 1;
}
