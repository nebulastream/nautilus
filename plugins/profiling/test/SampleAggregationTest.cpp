#include "ExecutionTest.hpp"
#include "JitSymbolResolver.hpp"
#include "SampleAggregation.hpp"
#include "TemporaryDirectory.hpp"
#include "ThreadSlots.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/compiler/JitSymbolRegistry.hpp"
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <linux/perf_event.h>
#include <perfcpp/sampler.hpp>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// How raw samples become a report. The samples are made up, so these tests run where the kernel gives no counters,
// which is where all of SamplerTest.cpp skips.

using namespace nautilus;
using compiler::JitSymbolRegistry;
using profiling::SymbolOrigin;

extern "C" [[gnu::noinline, gnu::used]] int nautilus_profiling_test_host_function(int x) {
	return x + 1;
}

namespace {

/// Addresses that belong to this test: no engine publishes code here, and no ELF function is here either.
alignas(64) char code[4096];

uintptr_t at(size_t offset) {
	return reinterpret_cast<uintptr_t>(code) + offset;
}

/// A compile that published `code[from, to)` under a name, withdrawn at the end like that of a module that is freed.
class PublishedModule {
public:
	explicit PublishedModule(const std::string& id) : index(JitSymbolRegistry::instance().intern(id)) {
	}
	~PublishedModule() {
		JitSymbolRegistry::instance().remove(index);
	}
	PublishedModule(const PublishedModule&) = delete;
	PublishedModule& operator=(const PublishedModule&) = delete;

	void add(size_t from, size_t to, std::string name) const {
		JitSymbolRegistry::instance().add({at(from), at(to), std::move(name), index});
	}

	const compiler::ModuleIndex index;
};

perf::Sample sample(uintptr_t pointer) {
	perf::Sample result;
	result.instruction_execution().logical_instruction_pointer(pointer);
	return result;
}

/// As the kernel writes it: the leaf first.
perf::Sample sample(uintptr_t pointer, std::vector<uintptr_t> callchain) {
	auto result = sample(pointer);
	result.instruction_execution().callchain(std::move(callchain));
	return result;
}

profiling::SampleReport aggregate(std::vector<perf::Sample> samples) {
	return profiling::detail::aggregate(perf::SampleResult(std::move(samples)));
}

} // namespace

TEST_CASE("samples are counted per symbol and per compile", "[profiling][aggregation]") {
	const PublishedModule first("aggregation-test_#FIRST"), second("aggregation-test_#SECOND");
	first.add(0, 100, "execute");
	first.add(100, 200, "execute::scan");
	second.add(200, 300, "execute");

	// one sample has no instruction pointer, which the kernel may do; it is not part of the profile
	const auto report =
	    aggregate({sample(at(0)), sample(at(99)), sample(at(50)), sample(at(100)), perf::Sample(), sample(at(200)),
	               sample(at(250)), sample(at(299)), sample(at(299)), sample(at(300))});

	CHECK(report.total() == 9);
	CHECK(report.jitSamples() == 8);
	REQUIRE(report.sites().size() == 4);
	const auto& sites = report.sites();
	CHECK(sites[0].symbol == "execute @SECOND");
	CHECK(sites[0].module == "aggregation-test_#SECOND");
	CHECK(sites[0].samples == 4);
	CHECK(sites[0].share == Catch::Approx(100.0 * 4 / 9));
	CHECK(sites[1].symbol == "execute @FIRST");
	CHECK(sites[1].samples == 3);
	// the end of a range is not in it, and equally hot sites are in the order of their names
	CHECK(sites[2].origin == SymbolOrigin::Unresolved);
	CHECK(sites[2].symbol.starts_with("0x"));
	CHECK(sites[2].module.empty());
	CHECK(sites[3].symbol == "execute::scan");
	CHECK(sites[3].samples == 1);
}

TEST_CASE("equally hot symbols of two compiles are in the order of the compiles", "[profiling][aggregation]") {
	const PublishedModule second("aggregation-test_#B"), first("aggregation-test_#A");
	first.add(0, 100, "execute");
	second.add(100, 200, "execute");
	const auto report = aggregate({sample(at(100)), sample(at(0))});
	REQUIRE(report.sites().size() == 2);
	CHECK(report.sites()[0].symbol == "execute @A");
	CHECK(report.sites()[1].symbol == "execute @B");
}

TEST_CASE("without call chains the regions of a name are the stack", "[profiling][aggregation]") {
	const PublishedModule module("aggregation-test_#A");
	module.add(0, 100, "execute::query::mix");
	module.add(100, 200, "execute::query");
	const auto report = aggregate({sample(at(1)), sample(at(2)), sample(at(100))});
	REQUIRE(report.stacks().size() == 2);
	CHECK(report.stacks()[0].samples == 2);
	REQUIRE(report.stacks()[0].frames.size() == 3);
	CHECK(report.stacks()[0].frames[1].name == "execute::query");
	CHECK(report.foldedStacks() == "execute;execute::query;execute::query::mix 2\nexecute;execute::query 1\n");
}

TEST_CASE("a call chain becomes a stack with the root first", "[profiling][aggregation]") {
	const PublishedModule module("aggregation-test_#A");
	module.add(0, 100, "execute");
	module.add(100, 200, "helper");
	module.add(200, 300, "caller");

	// the kernel separates its part from ours by markers, which are not addresses
	const auto user = static_cast<uintptr_t>(PERF_CONTEXT_USER);
	const auto report = aggregate({
	    sample(at(110), {user, at(110), at(10), at(200)}),
	    // another place in the same functions is the same stack, and a leaf that is missing in the chain is added
	    sample(at(120), {user, at(20), at(210)}),
	    // a call of a function by itself is one frame
	    sample(at(30), {user, at(30), at(40), at(200)}),
	    sample(at(50), {}),
	});
	CHECK(report.total() == 4);
	REQUIRE(report.stacks().size() == 3);
	CHECK(report.stacks()[0].samples == 2);
	const auto folded = report.foldedStacks();
	CHECK(folded.find("caller;execute;helper 2\n") == 0);
	CHECK(folded.find("caller;execute 1\n") != std::string::npos);
	CHECK(folded.find("\nexecute 1\n") != std::string::npos);
	// a site counts where the sample was taken, not who called
	CHECK(report.sites()[0].symbol == "execute");
	CHECK(report.sites()[0].samples == 2);
	CHECK(report.sites().size() == 2);
}

TEST_CASE("samples in a line table are counted per line", "[profiling][aggregation]") {
	const testing::TemporaryDirectory directory;
	const auto dump = directory.path() + "/kernel.nir";
	const PublishedModule module("aggregation-test_#A");
	module.add(0, 100, "execute");
	JitSymbolRegistry::instance().addLines({{at(0), 3, module.index}, {at(40), 7, module.index}}, dump, module.index);

	const auto report = aggregate({sample(at(0)), sample(at(39)), sample(at(40)), sample(at(99)), sample(at(98)),
	                               sample(at(100)), sample(at(101)), sample(at(102))});
	CHECK(report.sourceFile() == dump);
	REQUIRE(report.sourceLines().size() == 2);
	CHECK(report.sourceLines()[0].line == 3);
	CHECK(report.sourceLines()[0].samples == 2);
	CHECK(report.sourceLines()[0].share == Catch::Approx(25.0));
	CHECK(report.sourceLines()[1].line == 7);
	CHECK(report.sourceLines()[1].samples == 3);
	CHECK(report.sourceLines()[1].share == Catch::Approx(37.5));
}

TEST_CASE("no samples are an empty report", "[profiling][aggregation]") {
	const auto report = aggregate({perf::Sample()});
	CHECK(report.empty());
	CHECK(report.sites().empty());
	CHECK(report.stacks().empty());
	CHECK(report.sourceLines().empty());
	CHECK(report.sourceFile().empty());
}

TEST_CASE("host code is named by its ELF symbol", "[profiling][aggregation]") {
	const auto address = reinterpret_cast<uintptr_t>(&nautilus_profiling_test_host_function);
	profiling::detail::SymbolResolver resolver;
	const auto host = resolver.resolve(address);
	CHECK(host.origin == SymbolOrigin::Host);
	CHECK(host.name.find("nautilus_profiling_test_host_function") != std::string::npos);
	CHECK(host.moduleIndex == compiler::NO_MODULE);

	const auto nothing = resolver.resolve(0x10);
	CHECK(nothing.origin == SymbolOrigin::Unresolved);
	CHECK(nothing.name == "0x10");
}

// The rest of what a Sampler does, with a clock of the kernel instead of the hardware counter that a virtual machine
// lacks: real samples of generated code are attributed to it.
TEST_CASE("samples of a software clock land in generated code", "[profiling][aggregation]") {
	const auto backends = testing::availableBackends({"mlir", "asmjit"});
	if (backends.empty()) {
		SKIP("no backend that publishes symbols");
	}
	const testing::ScratchDirectory scratch;
	for (const auto& backend : backends) {
		DYNAMIC_SECTION(backend) {
			engine::Options options;
			options.setOption("perf.sample", true);
			options.setOption("engine.backend", backend);
			const engine::NautilusEngine engine(options);
			auto kernel = engine.registerFunction(+[](val<uint64_t> n) -> val<uint64_t> {
				val<uint64_t> state = 1;
				for (val<uint64_t> i = 0; i < n; i = i + 1) {
					state = (state ^ i) * 2654435761ull; // without a closed form that LLVM could compute instead
				}
				return state;
			});

			perf::Sampler sampler;
			sampler.trigger("cpu-clock", perf::Period {1'000'000});
			sampler.values().logical_instruction_pointer(true);
			try {
				sampler.start();
			} catch (const std::exception& error) {
				SKIP("no software events: " << error.what());
			}
			uint64_t result = 0;
			const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
			while (std::chrono::steady_clock::now() < end) {
				result ^= kernel(1'000'000);
			}
			sampler.stop();
			const auto report = profiling::detail::aggregate(sampler.result());
			sampler.close();

			CHECK(result != 1);
			INFO(report.table());
			REQUIRE(report.total() > 0);
			// nearly all of the time is spent in the loop
			CHECK(report.jitSamples() * 2 > report.total());
			CHECK(report.sites().front().origin == SymbolOrigin::Jit);
			CHECK_FALSE(report.sourceLines().empty());
		}
	}
}

TEST_CASE("a thread keeps its slot until the slots are cleared", "[profiling][slots]") {
	using profiling::detail::ThreadSlots;
	ThreadSlots slots(2);
	CHECK(slots.capacity() == 2);
	CHECK(slots.current() == ThreadSlots::INVALID);
	CHECK(slots.assigned().empty());
	CHECK(slots.acquire() == 0);
	CHECK(slots.acquire() == 0);
	CHECK(slots.current() == 0);

	// both threads live until both have a slot: the id of a thread that ended may be given to the next one
	uint16_t second = 0, third = 0, thirdCurrent = 0;
	std::thread([&] {
		second = slots.acquire();
		std::thread([&] {
			third = slots.acquire();
			thirdCurrent = slots.current();
		}).join();
	}).join();
	CHECK(second == 1);
	CHECK(third == ThreadSlots::INVALID);
	CHECK(thirdCurrent == ThreadSlots::INVALID);
	CHECK(slots.assigned() == std::vector<uint16_t> {0, 1});

	slots.clear();
	CHECK(slots.current() == ThreadSlots::INVALID);
	CHECK(slots.assigned().empty());
	std::thread([&] { second = slots.acquire(); }).join();
	CHECK(second == 0);
}
