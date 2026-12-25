// The loop vectorizer from the outside: functions written with val<T>, compiled by the engine with `simd.vectorize`.
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/simd/plugin.hpp"
#include <catch2/catch_all.hpp>
#include <fstream>
#include <random>
#include <string>
#include <variant>
#include <vector>

namespace nautilus::engine {

namespace {

val<int64_t> selectBelow(val<int32_t*> in, val<int32_t*> out, val<int64_t> n, val<int32_t> limit) {
	val<int64_t> kept = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> x = *(in + i);
		if (x < limit) {
			*(out + kept) = x;
			kept = kept + 1;
		}
	}
	return kept;
}

val<double> filteredRevenue(val<int32_t*> date, val<double*> price, val<double*> discount, val<int64_t> n) {
	val<double> sum = 0.0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> d = *(date + i);
		if (d >= 100 && d < 400) {
			val<double> off = *(discount + i);
			if (off >= 0.05) {
				sum = sum + *(price + i) * off;
			}
		}
	}
	return sum;
}

std::vector<std::string> backends() {
	std::vector<std::string> names;
#ifdef ENABLE_COMPILER
	for (const char* name : {"tbc", "asmjit", "mlir", "cpp"}) {
		if (compiler::CompilationBackendRegistry::getInstance()->hasBackend(name)) {
			names.emplace_back(name);
		}
	}
#endif
	return names;
}

std::string decisions(const compiler::CompilationStatistics& statistics) {
	const auto* value = statistics.find("irPasses.simd.vectorize.decisions");
	return value != nullptr ? std::get<std::string>(*value) : "";
}

/// Turns the vectorizer on, also for the loops that it leaves alone on AArch64 because NEON makes them slower.
void vectorizeIn(Options& options) {
	options.setOption("simd.vectorize", true);
#if defined(__aarch64__) || defined(_M_ARM64)
	options.setOption("simd.isa", std::string("neon"));
#endif
}

Options optionsFor(const std::string& backend) {
	Options options;
	options.setOption("engine.backend", backend);
	vectorizeIn(options);
	options.setOption("ir.verifyAfterEachPass", true);
	return options;
}

} // namespace

TEST_CASE("the engine vectorizes loops over columns", "[passes][vectorize]") {
	std::mt19937_64 random(3);
	std::vector<int32_t> date(1003);
	std::vector<double> price(date.size()), discount(date.size());
	for (size_t i = 0; i < date.size(); ++i) {
		date[i] = static_cast<int32_t>(random() % 500);
		price[i] = static_cast<double>(random() % 100000) / 100;
		discount[i] = static_cast<double>(random() % 11) / 100;
	}
	for (const auto& backend : backends()) {
		for (const std::string isa : {"auto", "scalar", "calls"}) {
			if (isa == "calls" && backend != "tbc") {
				continue; // the same as "auto"
			}
			INFO(backend << " " << isa);
			auto options = optionsFor(backend);
			if (isa != "auto") {
				options.setOption("simd.isa", isa);
			}
			NautilusEngine engine(options);
			auto select = engine.registerFunction(selectBelow);
			auto revenue = engine.registerFunction(filteredRevenue);
			for (const int64_t n : {0, 1, 7, 16, 64, 1003}) {
				std::vector<int32_t> want, got(date.size() + 1, -7);
				double sum = 0;
				for (int64_t i = 0; i < n; ++i) {
					if (date[i] < 250) {
						want.push_back(date[i]);
					}
					if (date[i] >= 100 && date[i] < 400 && discount[i] >= 0.05) {
						sum += price[i] * discount[i];
					}
				}
				REQUIRE(select(date.data(), got.data(), n, 250) == static_cast<int64_t>(want.size()));
				REQUIRE(std::equal(want.begin(), want.end(), got.begin()));
				// nothing behind the rows that are kept is written
				REQUIRE(std::all_of(got.begin() + static_cast<int64_t>(want.size()), got.end(),
				                    [](int32_t v) { return v == -7; }));
				REQUIRE(revenue(date.data(), price.data(), discount.data(), n) == sum);
			}
			if (isa != "auto") {
				CHECK(decisions(*select.getStatistics()).find(": vectorized, ") != std::string::npos);
				CHECK(decisions(*revenue.getStatistics()).find(": vectorized, ") != std::string::npos);
			}
		}
	}
}

TEST_CASE("a loop is not vectorized unless the option is set", "[passes][vectorize]") {
	for (const auto& backend : backends()) {
		INFO(backend);
		Options options;
		options.setOption("engine.backend", backend);
		NautilusEngine engine(options);
		auto select = engine.registerFunction(selectBelow);
		int32_t in[] = {1, 5, 2}, out[] = {0, 0, 0};
		REQUIRE(select(in, out, 3, 3) == 2);
		REQUIRE(decisions(*select.getStatistics()).empty());
	}
}

#ifdef ENABLE_MLIR_BACKEND
// LLVM is told to leave the vector loop and the loop of the last rows as they are, and no other loop.
TEST_CASE("LLVM does not unroll a vectorized loop and what is behind it", "[passes][vectorize]") {
	for (const bool vectorize : {true, false}) {
		auto options = optionsFor("mlir");
		options.setOption("simd.vectorize", vectorize);
		options.setOption("mlir.eager_compilation", true);
		options.setOption("dump.before_llvm_optimization", true);
		const NautilusEngine engine(options);
		auto function = engine.registerFunction(selectBelow);
		std::ifstream file {std::string(function.getExecutable()->getGeneratedFile("before_llvm_optimization"))};
		REQUIRE(file.good());
		size_t backEdges = 0;
		bool disabled = false;
		for (std::string line; std::getline(file, line);) {
			backEdges += line.find("br ") != std::string::npos && line.find("!llvm.loop") != std::string::npos;
			disabled |= line.find("llvm.loop.unroll.disable") != std::string::npos;
		}
		REQUIRE(backEdges == (vectorize ? 2 : 0));
		REQUIRE(disabled == vectorize);
	}
}
#endif

TEST_CASE("the promoted tier has the vector loop", "[passes][vectorize][tiering]") {
	if (backends().empty() || !compiler::CompilationBackendRegistry::getInstance()->hasBackend("mlir")) {
		SKIP("needs two tiers");
	}
	Options options;
	vectorizeIn(options);
	NautilusEngine engine(options);
	auto select = engine.registerFunction(selectBelow);
	std::vector<int32_t> in(100), out(100);
	for (size_t i = 0; i < in.size(); ++i) {
		in[i] = static_cast<int32_t>(i % 10);
	}
	REQUIRE(select(in.data(), out.data(), 100, 4) == 40);
	engine.waitForPromotions();
	REQUIRE(select(in.data(), out.data(), 100, 4) == 40);
	REQUIRE(decisions(*select.getStatistics()).find("vectorized, ") != std::string::npos);
}

} // namespace nautilus::engine
