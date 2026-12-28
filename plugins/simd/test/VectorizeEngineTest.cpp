// The loop vectorizer from the outside: functions written with val<T>, compiled by the engine with `simd.vectorize`.
#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/simd/plugin.hpp"
#include <algorithm>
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

/// Two filters over a column, as explicit loops with what their author says about each.
val<int64_t> twoFilters(val<int32_t*> in, val<int32_t*> low, val<int32_t*> high, val<int64_t> n, val<int32_t> limit,
                        const LoopAttributes& first, const LoopAttributes& second) {
	val<int64_t> below = 0;
	For(
	    val<int64_t>(0), n,
	    [&](val<int64_t> i) {
		    val<int32_t> x = *(in + i);
		    If(x < limit, [&] {
			    *(low + below) = x;
			    below = below + 1;
		    });
	    },
	    first);
	val<int64_t> above = 0;
	For(
	    val<int64_t>(0), n,
	    [&](val<int64_t> i) {
		    val<int32_t> x = *(in + i);
		    If(x >= limit, [&] {
			    *(high + above) = x;
			    above = above + 1;
		    });
	    },
	    second);
	return below * 1000 + above;
}

using Filters = val<int64_t> (*)(val<int32_t*>, val<int32_t*>, val<int32_t*>, val<int64_t>, val<int32_t>);
const Filters firstAsks =
    +[](val<int32_t*> in, val<int32_t*> low, val<int32_t*> high, val<int64_t> n, val<int32_t> limit) {
	    return twoFilters(in, low, high, n, limit, {.vectorize = LoopAttributes::Vectorize::Enable}, {});
    };
const Filters firstRefuses =
    +[](val<int32_t*> in, val<int32_t*> low, val<int32_t*> high, val<int64_t> n, val<int32_t> limit) {
	    return twoFilters(in, low, high, n, limit, {.vectorize = LoopAttributes::Vectorize::Disable}, {});
    };
const Filters firstPromises = +[](val<int32_t*> in, val<int32_t*> low, val<int32_t*> high, val<int64_t> n,
                                  val<int32_t> limit) {
	return twoFilters(in, low, high, n, limit, {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true}, {});
};

/// The same two filters as native loops, of which the first says in its body that it wants vector code.
val<int64_t> nativeFilters(val<int32_t*> in, val<int32_t*> low, val<int32_t*> high, val<int64_t> n,
                           val<int32_t> limit) {
	val<int64_t> below = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		annotateLoop({.vectorize = LoopAttributes::Vectorize::Enable});
		val<int32_t> x = *(in + i);
		if (x < limit) {
			*(low + below) = x;
			below = below + 1;
		}
	}
	val<int64_t> above = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> x = *(in + i);
		if (x >= limit) {
			*(high + above) = x;
			above = above + 1;
		}
	}
	return below * 1000 + above;
}

/// A lookup for every row: vectorized only with the promise that `out` is memory of its own.
template <bool PROMISE>
val<int64_t> lookUp(val<int32_t*> key, val<int64_t*> table, val<int64_t*> out, val<int64_t> n) {
	For(
	    val<int64_t>(0), n, [&](val<int64_t> i) { *(out + i) = *(table + *(key + i)); },
	    LoopAttributes {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = PROMISE});
	return n;
}

std::vector<std::string> backends() {
	return testing::availableBackends({"tbc", "asmjit", "mlir", "cpp"});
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

TEST_CASE("what is said about a loop decides whether it is vectorized", "[passes][vectorize]") {
	std::mt19937_64 random(5);
	std::vector<int32_t> in(301);
	for (auto& x : in) {
		x = static_cast<int32_t>(random() % 100);
	}
	const int64_t below = std::count_if(in.begin(), in.end(), [](int32_t x) { return x < 40; });
	const int64_t expected = below * 1000 + (static_cast<int64_t>(in.size()) - below);
	const auto count = [](const std::string& text, const std::string& part) {
		size_t n = 0;
		for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
			++n;
		}
		return n;
	};
	struct Case {
		const char* name;
		Filters function;
		bool option;
		size_t vectorized, refused;
		bool checks;
	};
	const Case cases[] = {
	    // only the loop that asks, where the option is off
	    {"asks, option off", firstAsks, false, 1, 0, true},
	    {"asks, option on", firstAsks, true, 2, 0, true},
	    // the loop that says no stays, where the option is on
	    {"refuses, option on", firstRefuses, true, 1, 1, true},
	    {"refuses, option off", firstRefuses, false, 0, 0, false},
	    // a promise about the one loop: no checks for it
	    {"promises, option off", firstPromises, false, 1, 0, false},
	    // a native loop says it from its body
	    {"native loop asks, option off", nativeFilters, false, 1, 0, true},
	    {"native loop asks, option on", nativeFilters, true, 2, 0, true},
	};
	for (const auto& backend : backends()) {
		for (const auto& c : cases) {
			DYNAMIC_SECTION(backend << ", " << c.name) {
				auto options = optionsFor(backend);
				options.setOption("simd.vectorize", c.option);
				if (backend == "tbc" || backend == "cpp") {
					// these have no vectors of their own: the vector loop is made and then written as scalar code
					options.setOption("simd.isa", std::string("scalar"));
				}
				NautilusEngine engine(options);
				auto filters = engine.registerFunction(c.function);
				std::vector<int32_t> low(in.size() + 16, -1), high(in.size() + 16, -1);
				REQUIRE(filters(in.data(), low.data(), high.data(), static_cast<int64_t>(in.size()), 40) == expected);
				CHECK(std::all_of(low.begin(), low.begin() + below, [](int32_t x) { return x >= 0 && x < 40; }));
				CHECK(std::all_of(high.begin(), high.end() - 16 - below, [](int32_t x) { return x >= 40; }));
				CHECK(low[static_cast<size_t>(below)] == -1);
				const auto said = decisions(*filters.getStatistics());
				INFO(said);
				CHECK(count(said, ": vectorized, ") == c.vectorized);
				CHECK(count(said, "its author keeps it scalar") == c.refused);
				CHECK(count(said, " loop ^b") == c.vectorized + c.refused);
				CHECK((said.find("overlap checks") != std::string::npos) == c.checks);
			}
		}
	}
}

TEST_CASE("a promise about one loop lets its lookups be vectorized", "[passes][vectorize]") {
	std::vector<int64_t> table(64);
	std::vector<int32_t> key(203);
	for (size_t i = 0; i < table.size(); ++i) {
		table[i] = static_cast<int64_t>(i * i) - 9;
	}
	for (size_t i = 0; i < key.size(); ++i) {
		key[i] = static_cast<int32_t>((i * 37) % table.size());
	}
	for (const auto& backend : backends()) {
		for (const bool promise : {false, true}) {
			DYNAMIC_SECTION(backend << (promise ? ", with the promise" : ", without")) {
				auto options = optionsFor(backend);
				options.setOption("simd.vectorize", false);
				if (backend == "tbc" || backend == "cpp") {
					options.setOption("simd.isa", std::string("scalar"));
				}
				NautilusEngine engine(options);
				auto look = promise ? engine.registerFunction(lookUp<true>) : engine.registerFunction(lookUp<false>);
				std::vector<int64_t> out(key.size(), 0);
				REQUIRE(look(key.data(), table.data(), out.data(), static_cast<int64_t>(key.size())) ==
				        static_cast<int64_t>(key.size()));
				for (size_t i = 0; i < key.size(); ++i) {
					REQUIRE(out[i] == table[static_cast<size_t>(key[i])]);
				}
				const auto said = decisions(*look.getStatistics());
				INFO(said);
				// the loop asked, so there is a decision either way
				CHECK((said.find(": vectorized, ") != std::string::npos) == promise);
				CHECK((said.find(": not vectorized:") != std::string::npos) == !promise);
				CHECK(said.find("checks") == std::string::npos);
			}
		}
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
	options.setOption("engine.tiered.promotion", std::string("eager")); // promoted before it is hot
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
