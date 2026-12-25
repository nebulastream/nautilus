// How much faster loops are with `simd.vectorize`, and how much longer they take to compile: the numbers of
// docs/vectorization.md. Prints a table and checks nothing. Arguments: the backends (default: asmjit and mlir).
#include "nautilus/Engine.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/simd/plugin.hpp"
#include "nautilus/vector.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace nautilus::engine { namespace {

using Kernel = val<int64_t> (*)(val<int32_t*>, val<double*>, val<double*>, val<int64_t*>, val<int64_t>, val<int32_t>);

val<int64_t> append(val<int32_t*> key, val<double*>, val<double*>, val<int64_t*> out, val<int64_t> n,
                    val<int32_t> bound) {
	val<int64_t> k = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound) {
			out[k] = i;
			k = k + 1;
		}
	}
	return k;
}

val<int64_t> appendProduct(val<int32_t*> key, val<double*> price, val<double*> discount, val<int64_t*> memory,
                           val<int64_t> n, val<int32_t> bound) {
	auto out = static_cast<val<double*>>(static_cast<val<void*>>(memory));
	val<int64_t> k = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound) {
			out[k] = val<double>(price[i]) * (val<double>(1.0) - discount[i]);
			k = k + 1;
		}
	}
	return k;
}

val<int64_t> sumOfIntegers(val<int32_t*> key, val<double*>, val<double*>, val<int64_t*> values, val<int64_t> n,
                           val<int32_t> bound) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound) {
			sum = sum + values[i];
		}
	}
	return sum;
}

val<int64_t> sumOfDoubles(val<int32_t*> key, val<double*> price, val<double*> discount, val<int64_t*>, val<int64_t> n,
                          val<int32_t> bound) {
	val<double> sum = 0.0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound) {
			sum = sum + price[i] * discount[i];
		}
	}
	return static_cast<val<int64_t>>(sum);
}

val<int64_t> fiveCompares(val<int32_t*> key, val<double*> price, val<double*> discount, val<int64_t*> quantity,
                          val<int64_t> n, val<int32_t> bound) {
	val<double> sum = 0.0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound && key[i] >= 0) {
			if (discount[i] >= 0.0 && discount[i] <= 0.09) {
				if (quantity[i] < 24) {
					sum = sum + price[i] * discount[i];
				}
			}
		}
	}
	return static_cast<val<int64_t>>(sum);
}

val<int64_t> count(val<int32_t*> key, val<double*>, val<double*>, val<int64_t*>, val<int64_t> n, val<int32_t> bound) {
	val<int64_t> kept = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound) {
			kept = kept + 1;
		}
	}
	return kept;
}

val<int64_t> sumOfKeys(val<int32_t*> key, val<double*>, val<double*>, val<int64_t*>, val<int64_t> n,
                       val<int32_t> bound) {
	val<int32_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (key[i] < bound) {
			sum = sum + key[i];
		}
	}
	return static_cast<val<int64_t>>(sum);
}

val<int64_t> productOfColumns(val<int32_t*>, val<double*> price, val<double*> discount, val<int64_t*> memory,
                              val<int64_t> n, val<int32_t>) {
	auto out = static_cast<val<double*>>(static_cast<val<void*>>(memory));
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		out[i] = val<double>(price[i]) * discount[i];
	}
	return n;
}

constexpr std::array<std::pair<const char*, Kernel>, 8> KERNELS {{{"append rows", append},
                                                                  {"append product", appendProduct},
                                                                  {"sum of integers", sumOfIntegers},
                                                                  {"sum of doubles", sumOfDoubles},
                                                                  {"five compares", fiveCompares},
                                                                  {"count", count},
                                                                  {"sum of the key", sumOfKeys},
                                                                  {"no filter", productOfColumns}}};
constexpr int64_t ROWS = 32768;

/// The best of `rounds` runs of each function in ns. They take turns, so that a busy machine slows down both.
template <class A, class B>
std::pair<double, double> best(int rounds, A&& a, B&& b) {
	const auto once = [](auto& f) {
		const auto start = std::chrono::steady_clock::now();
		f();
		return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
	};
	auto result = std::make_pair(std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
	for (int i = 0; i < rounds; ++i) {
		result.first = std::min(result.first, once(a));
		result.second = std::min(result.second, once(b));
	}
	return result;
}

void measure(const std::string& backend) {
	std::mt19937 random(1);
	std::vector<int32_t> key(ROWS);
	std::vector<double> price(ROWS), discount(ROWS);
	std::vector<int64_t> memory(ROWS);
	for (size_t i = 0; i < key.size(); ++i) {
		key[i] = static_cast<int32_t>(random() % 1000);
		price[i] = static_cast<double>(random() % 1000);
		discount[i] = 0.01 * static_cast<double>(random() % 9);
	}
	Options scalar;
	scalar.setOption("engine.backend", backend);
	scalar.setOption("mlir.eager_compilation", true);
	auto vectorized = scalar;
	vectorized.setOption("simd.vectorize", true);
	const NautilusEngine engines[] = {NautilusEngine(scalar), NautilusEngine(vectorized)};

	constexpr std::array<int32_t, 9> KEPT {0, 1, 10, 25, 50, 75, 90, 99, 100};
	std::printf("\n%s: speedup by rows kept, ns for 7 rows, us to compile\n%-16s", backend.c_str(), "");
	for (const auto percent : KEPT) {
		std::printf(" %4d%%", percent);
	}
	std::printf("  %13s  %15s\n", "7 rows", "compile");
	for (const auto& [name, kernel] : KERNELS) {
		auto before = engines[0].registerFunction(kernel);
		auto after = engines[1].registerFunction(kernel);
		volatile int64_t sink = 0;
		const auto run = [&](auto& f, int64_t n, int32_t bound) {
			sink = f(key.data(), price.data(), discount.data(), memory.data(), n, bound);
		};
		std::printf("%-16s", name);
		for (const auto percent : KEPT) {
			std::fill(memory.begin(), memory.end(), 1);
			const auto [a, b] =
			    best(150, [&] { run(before, ROWS, percent * 10); }, [&] { run(after, ROWS, percent * 10); });
			std::printf(" %5.2f", a / b);
		}
		constexpr int CALLS = 1000;
		const auto few = [&](auto& f) {
			for (int i = 0; i < CALLS; ++i) {
				run(f, 7, 500);
			}
		};
		const auto [shortA, shortB] = best(50, [&] { few(before); }, [&] { few(after); });
		const auto [compileA, compileB] = best(
		    backend == "mlir" ? 10 : 100, [&] { static_cast<void>(engines[0].registerFunction(kernel)); },
		    [&] { static_cast<void>(engines[1].registerFunction(kernel)); });
		std::printf("  %5.1f -> %4.1f  %6.0f -> %5.0f\n", shortA / CALLS, shortB / CALLS, compileA / 1000,
		            compileB / 1000);
	}
}

}} // namespace nautilus::engine

int main(int argc, char** argv) {
	std::vector<std::string> backends(argv + 1, argv + argc);
	if (backends.empty()) {
		backends = {"asmjit", "mlir"};
	}
	// (loops that the pass leaves alone on this CPU have a speedup of 1)
	std::printf("vectors of up to %zu bytes, %lld rows\n", nautilus::RuntimeSimdWidth(),
	            static_cast<long long>(nautilus::engine::ROWS));
	for (const auto& backend : backends) {
		if (nautilus::compiler::CompilationBackendRegistry::getInstance()->hasBackend(backend)) {
			nautilus::engine::measure(backend);
		}
	}
	return 0;
}
