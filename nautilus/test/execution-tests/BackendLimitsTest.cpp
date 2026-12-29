#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/function.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <exception>
#include <string>
#include <vector>
#if defined(__linux__) || defined(__APPLE__)
#include <csignal>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

// the sanitizers handle the signal themselves, and TSan has no threads after a fork
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define NAUTILUS_TEST_SANITIZED
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define NAUTILUS_TEST_SANITIZED
#endif
#endif

// A function that is larger than a backend can encode: it compiles and computes the right result, or the compilation
// fails with what is too large. tbc numbers registers and call sites with 16 bits.

#ifdef ENABLE_TRACING
namespace nautilus::engine {

namespace {

int64_t addOne(int64_t x) {
	return x + 1;
}

/// `count` values that are all alive at once, then their sum.
template <int count>
val<int64_t> manyLiveValues(val<int64_t> x) {
	std::vector<val<int64_t>> values;
	values.reserve(count);
	for (static_val<int> i = 0; i < count; ++i) {
		values.push_back(x + static_cast<int64_t>(i));
	}
	val<int64_t> sum = 0;
	for (static_val<int> i = 0; i < count; ++i) {
		sum = sum + values[i];
	}
	return sum;
}

/// `count` calls of a native function, each a call site of its own.
template <int count>
val<int64_t> manyCalls(val<int64_t> x) {
	for (static_val<int> i = 0; i < count; ++i) {
		x = invoke(addOne, x);
	}
	return x;
}

int64_t sumOfLiveValues(int64_t x, int64_t count) {
	return count * x + count * (count - 1) / 2;
}

template <typename Compile>
void compilesOrSaysWhy(const std::string& backend, const char* limit, int64_t expected, Compile&& compile) {
	auto engine = testing::makeEngine(backend);
	try {
		auto function = compile(engine);
		// a backend without that limit, or one that got along with less
		CHECK(function(3) == expected);
	} catch (const std::exception& e) {
		CHECK_THAT(e.what(), Catch::Matchers::ContainsSubstring(limit));
	}
	// and the engine goes on
	CHECK(engine.registerFunction(manyCalls<2>)(1) == 3);
}

template <size_t Size>
struct Sized {
	uint8_t bytes[Size];
};

int64_t addOneTo(int64_t x, const uint8_t* first, const uint8_t* second) noexcept {
	return x + (first != second ? 1 : 0);
}

/// Two objects of `size` bytes on the stack.
template <size_t size>
val<int64_t> twoStackObjects(val<int64_t> x) {
	auto first = nautilus::details::nautilus_alloca<Sized<size>>();
	auto second = nautilus::details::nautilus_alloca<Sized<size>>();
	return invoke(addOneTo, x, static_cast<val<uint8_t*>>(first), static_cast<val<uint8_t*>>(second));
}

} // namespace

TEST_CASE("Backend limits: within the limits of tbc", "[limits]") {
	for (const auto& backend : testing::availableBackends({"tbc"})) {
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			CHECK(engine.registerFunction(manyLiveValues<5000>)(3) == sumOfLiveValues(3, 5000));
			CHECK(engine.registerFunction(manyCalls<5000>)(3) == 5003);
		}
	}
}

TEST_CASE("Backend limits: more registers than tbc can number", "[limits]") {
	for (const auto& backend : testing::availableBackends({"tbc"})) {
		DYNAMIC_SECTION(backend) {
			compilesOrSaysWhy(backend, "tbc: function requires more than 65534 registers", sumOfLiveValues(3, 70000),
			                  [](NautilusEngine& engine) { return engine.registerFunction(manyLiveValues<70000>); });
		}
	}
}

TEST_CASE("Backend limits: more call sites than tbc can number", "[limits]") {
	for (const auto& backend : testing::availableBackends({"tbc"})) {
		DYNAMIC_SECTION(backend) {
			compilesOrSaysWhy(backend, "tbc: too many call sites in program", 70003,
			                  [](NautilusEngine& engine) { return engine.registerFunction(manyCalls<70000>); });
		}
	}
}

// The sizes add up to 4 GiB, which is 0 in 32 bits: the frame must not be a small one.
TEST_CASE("Backend limits: stack objects of 4 GiB", "[limits]") {
	for (const auto& backend : testing::availableBackends()) {
		if (backend == "cpp") {
			continue; // no limit of its own: the code would overflow the stack
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			CHECK_THROWS_WITH(engine.registerFunction(twoStackObjects<size_t {1} << 31>),
			                  Catch::Matchers::ContainsSubstring("the stack slots of a function take"));
			CHECK(engine.registerFunction(twoStackObjects<64>)(1) == 2);
		}
	}
}

#if (defined(__linux__) || defined(__APPLE__)) && !defined(NAUTILUS_TEST_SANITIZED)

// Below the stack that the code runs on are a guard page and then memory of something else, as below that of any
// thread. A frame that is larger than the stack must run into the guard page, not over it.
TEST_CASE("Backend limits: a large frame does not skip the guard page", "[limits]") {
	constexpr size_t frame = size_t {4} << 20;
	constexpr size_t other = 3 * frame;
	constexpr size_t stack = size_t {1} << 20;
	const auto page = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
	for (const auto& backend : testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			auto function = engine.registerFunction(twoStackObjects<frame>);
			auto* memory = static_cast<uint8_t*>(
			    ::mmap(nullptr, other + page + stack, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
			REQUIRE(memory != MAP_FAILED);
			REQUIRE(::mprotect(memory + other, page, PROT_NONE) == 0);

			constexpr int REFUSED = 3;
			const pid_t child = ::fork();
			REQUIRE(child >= 0);
			if (child == 0) {
				// no handler and no core file for the signal that is expected
				const rlimit none {0, 0};
				::setrlimit(RLIMIT_CORE, &none);
				::signal(SIGSEGV, SIG_DFL);
				::signal(SIGBUS, SIG_DFL);
				pthread_attr_t attributes;
				::pthread_attr_init(&attributes);
				::pthread_attr_setstack(&attributes, memory + other + page, stack);
				const auto run = [](void* argument) -> void* {
					try {
						(*static_cast<decltype(function)*>(argument))(1);
					} catch (const std::exception&) {
						::_exit(REFUSED); // tbc has a stack of its own, and checks it
					}
					return nullptr;
				};
				pthread_t thread;
				if (::pthread_create(&thread, &attributes, run, &function) != 0) {
					::_exit(4);
				}
				::pthread_join(thread, nullptr);
				::_exit(0);
			}
			int status = 0;
			REQUIRE(::waitpid(child, &status, 0) == child);
			CAPTURE(status);
			const bool stopped = WIFSIGNALED(status) && (WTERMSIG(status) == SIGSEGV || WTERMSIG(status) == SIGBUS);
			const bool refused = WIFEXITED(status) && WEXITSTATUS(status) == REFUSED;
			CHECK((stopped || refused));
			CHECK(std::all_of(memory, memory + other, [](uint8_t byte) { return byte == 0; }));
			::munmap(memory, other + page + stack);
		}
	}
}

#endif

} // namespace nautilus::engine
#endif
