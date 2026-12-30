// The JavaScript library has its own version of the fallback of each registered intrinsic
// (plugins/wasm/js/intrinsics.js). This test calls all of them there and here, so an intrinsic that is new to a plugin
// fails it until the library has it.
#include "WasmLowering.hpp"
#include "WasmTestUtil.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Parser.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>

namespace nautilus::wasm {
namespace {

/// The memory of a call: the result, the arguments from word 1, and from word 8 on 32 bytes for each argument that is a
/// pointer.
using Words = std::array<int64_t, 40>;
constexpr size_t FIRST_POINTEE = 8;
constexpr uint32_t MAX_ARGUMENTS = FIRST_POINTEE - 1;

std::string typeText(nir::TypeWord word) {
	std::string text;
	switch (nir::typeOf(word)) {
	case nir::TypeId::Void:
		return "void";
	case nir::TypeId::Bool:
		text = "bool";
		break;
	case nir::TypeId::I8:
		text = "i8";
		break;
	case nir::TypeId::I16:
		text = "i16";
		break;
	case nir::TypeId::I32:
		text = "i32";
		break;
	case nir::TypeId::I64:
		text = "i64";
		break;
	case nir::TypeId::F32:
		text = "f32";
		break;
	case nir::TypeId::F64:
		text = "f64";
		break;
	case nir::TypeId::Ptr:
		text = "ptr";
		break;
	default:
		throw std::logic_error("no type of the pointer convention");
	}
	const auto kind = nir::extKindOf(word);
	return text + (kind == nir::ExtKind::Zext ? " zext" : kind == nir::ExtKind::Sext ? " sext" : "");
}

bool mayThrow(const ext::IntrinsicInfo& intrinsic) {
	return (intrinsic.attrs & (1u << 4)) == 0; // noUnwind
}

/// The functions `f0`, `f1`, …: each loads the arguments of an intrinsic from a `Words`, calls it, and stores the
/// result.
std::string moduleText(const std::vector<ext::IntrinsicInfo>& intrinsics) {
	std::string callees, functions;
	for (size_t i = 0; i < intrinsics.size(); ++i) {
		const auto& signature = intrinsics[i].signature;
		const auto index = std::to_string(i);
		std::string types, arguments, body;
		int next = 1;
		for (size_t p = 1; p < signature.size(); ++p) {
			const bool isPointer = nir::typeOf(signature[p]) == nir::TypeId::Ptr;
			const auto word = isPointer ? FIRST_POINTEE + (p - 1) * 4 : p;
			body += "  %" + std::to_string(next++) + " = add %0, " + std::to_string(word * 8) + ":i64\n";
			if (!isPointer) {
				const auto type = typeText(signature[p]);
				body += "  %" + std::to_string(next) + " = load %" + std::to_string(next - 1) + " : " +
				        type.substr(0, type.find(' ')) + "\n";
				++next;
			}
			types += (p == 1 ? "" : ", ") + typeText(signature[p]);
			arguments += (p == 1 ? "%" : ", %") + std::to_string(next - 1);
		}
		const auto result = nir::typeOf(signature[0]);
		callees += "callee #c" + index + " = intrinsic " + intrinsics[i].name + " : (" + types + ") -> " +
		           typeText(signature[0]) + (mayThrow(intrinsics[i]) ? "\n" : " attrs(noUnwind)\n");
		body += (result == nir::TypeId::Void ? std::string("  ") : "  %" + std::to_string(next) + " = ") + "call #c" +
		        index + "(" + arguments + ")" + (mayThrow(intrinsics[i]) ? " unwind caller\n" : "\n");
		if (result == nir::TypeId::Ptr) {
			// an address differs between the two; what is there does not
			body += "  %" + std::to_string(next + 1) + " = load %" + std::to_string(next) + " : i64\n";
			++next;
		}
		if (result != nir::TypeId::Void) {
			body += "  store %0, %" + std::to_string(next) + "\n";
		}
		functions += "func export @f" + index + " : (ptr) -> void {\n^b0(%0: ptr):\n" + body + "  ret\n}\n";
	}
	return "nir 1.0\n" + callees + functions;
}

/// The arguments of call @p round, in all combinations of a few values that are at the edges of something.
Words argumentsOf(const ext::IntrinsicInfo& intrinsic, uint32_t round) {
	static constexpr int64_t integers[] = {0, 1, -1, 5, 0x0123456789ABCDEF, INT64_MIN + 1, -4242424242, 31, 1 << 20};
	static constexpr double floats[] = {0.0, 0.5, -0.5, 1.0, 2.5, -2.5, 0.3, -1.0, 1234.75, -0.0, 0.7};
	// (what a conversion of these to an integer gives, and the absolute value of the smallest integer, is not defined)
	static constexpr double specialFloats[] = {std::numeric_limits<double>::infinity(),
	                                           -std::numeric_limits<double>::infinity(),
	                                           std::numeric_limits<double>::quiet_NaN()};
	const bool toInteger = nir::typeOf(intrinsic.signature[0]) == nir::TypeId::I64;
	const bool ofMemory = intrinsic.name.starts_with("core.");
	Words words {};
	uint32_t choice = round;
	auto pick = [&](size_t count) {
		const auto picked = choice % count;
		choice = choice / static_cast<uint32_t>(count) + round * 7;
		return picked;
	};
	for (size_t p = 1; p < intrinsic.signature.size(); ++p) {
		switch (nir::typeOf(intrinsic.signature[p])) {
		case nir::TypeId::F32:
		case nir::TypeId::F64: {
			const auto index = pick(std::size(floats) + (toInteger ? 0 : std::size(specialFloats)));
			const double value = index < std::size(floats) ? floats[index] : specialFloats[index - std::size(floats)];
			words[p] = nir::typeOf(intrinsic.signature[p]) == nir::TypeId::F32
			               ? std::bit_cast<int32_t>(static_cast<float>(value))
			               : std::bit_cast<int64_t>(value);
			break;
		}
		case nir::TypeId::Bool:
			words[p] = static_cast<int64_t>(pick(2));
			break;
		case nir::TypeId::Ptr:
			for (size_t word = 0; word < 4; ++word) {
				words[FIRST_POINTEE + (p - 1) * 4 + word] = integers[pick(std::size(integers))];
			}
			break;
		default:
			words[p] = integers[pick(std::size(integers))];
			if (ofMemory && nir::typeOf(intrinsic.signature[p]) == nir::TypeId::I64) {
				words[p] &= 31; // a number of bytes
			}
		}
	}
	return words;
}

} // namespace

TEST_CASE("Wasm: the JavaScript library has the intrinsics of the plugins", "[wasm]") {
	const auto& registry = ext::ExtensionRegistry::instance();
	std::vector<ext::IntrinsicInfo> intrinsics;
	for (uint32_t id = 0; id < registry.intrinsicCount(); ++id) {
		auto intrinsic = *registry.intrinsic(id);
		// as a module calls it when its values of extension types are in memory
		intrinsic.signature = ext::pointerConvention(intrinsic.signature);
		REQUIRE(intrinsic.signature.size() <= MAX_ARGUMENTS + 1);
		// the operations of vectors have an expansion, so no module that nautilus::wasm makes imports them
		if (!intrinsic.name.starts_with("simd.")) {
			intrinsics.push_back(intrinsic);
		}
	}
	REQUIRE(intrinsics.size() > 100);

	const auto parsed = nir::parse(moduleText(intrinsics));
	if (parsed.error) {
		FAIL(parsed.error->str());
	}
	for (const auto& diagnostic : parsed.verifierDiagnostics) {
		UNSCOPED_INFO(diagnostic.str());
	}
	REQUIRE(parsed.ok());
	const auto module = std::make_shared<nir::Module>(*parsed.module);

	const compiler::nirbackend::NirBackend* backend = nullptr;
	for (const auto* name : {"asmjit", "tbc", "mlir", "cpp"}) {
		backend = backend != nullptr ? backend : compiler::nirbackend::NirBackendRegistry::instance().find(name);
	}
	REQUIRE(backend != nullptr);
	const engine::Options options;
	compiler::DumpHandler dumpHandler(options, "intrinsics");
	compiler::CompilationStatistics statistics;
	const auto executable = backend->compile(module, {dumpHandler, options, &statistics, nullptr, {}});

	const testing::TemporaryDirectory directory;
	const auto expectedFile = directory.path() + "/expected.txt";
	std::ofstream expected(expectedFile);
	for (size_t i = 0; i < intrinsics.size(); ++i) {
		auto function = executable->getInvocableMember<void, int64_t*>("f" + std::to_string(i));
		for (uint32_t round = 0; round < 200; ++round) {
			auto words = argumentsOf(intrinsics[i], round);
			expected << intrinsics[i].name << " f" << i << " " << typeText(intrinsics[i].signature[0]);
			for (const auto word : words) {
				expected << " " << word;
			}
			try {
				function(words.data());
				expected << " returns";
			} catch (const std::exception&) {
				expected << " throws";
			}
			for (const auto word : words) {
				expected << " " << word;
			}
			expected << "\n";
		}
	}
	expected.close();

	for (const bool memory64 : {false, true}) {
		Options wasmOptions;
		wasmOptions.inlineIntrinsics = false;
		wasmOptions.memory64 = memory64;
		const auto file = directory.path() + (memory64 ? "/wide.wasm" : "/narrow.wasm");
		writeModule(detail::prepareAndLower(*module, wasmOptions), file);
		CHECK(runInNode("intrinsics.mjs", {file, expectedFile}) == std::vector<std::string> {});
	}
}

} // namespace nautilus::wasm
