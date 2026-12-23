// The loop vectorizer and the legalizer of vector operations against the reference evaluator: the vectorized module
// must leave the same bytes in memory and return the same value as the original, for inputs whose ranges overlap too.
#include "../common/NirEval.hpp"
#include "../common/VectorKernels.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Passes.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdlib>

using namespace nautilus;
using namespace nautilus::nir;
using passes::VectorTarget;
using testing::KernelInput;
using testing::VectorKernel;

namespace {

Module parseOk(std::string text) {
	const auto address = std::to_string(reinterpret_cast<uintptr_t>(&testing::mixBits));
	if (const auto at = text.find(" MIX"); at != std::string::npos) {
		text.replace(at + 1, 3, address);
	}
	text = testing::numbered(text);
	auto r = parse(text);
	std::string all = r.error ? r.error->str() + "\n" : "";
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(text << all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

/// Runs one pass and requires a valid result that survives the text form.
std::optional<Module> apply(std::unique_ptr<passes::Pass> pass, const Module& in, std::string* notes = nullptr) {
	engine::Options options;
	passes::PassContext context {options};
	std::vector<std::string> lines;
	context.notes = &lines;
	auto out = pass->run(in, context);
	if (notes != nullptr) {
		for (const auto& l : lines) {
			*notes += l + "\n";
		}
	}
	if (out) {
		std::string all;
		for (auto& d : verify(*out)) {
			all += d.str() + "\n";
		}
		INFO(all << print(*out));
		REQUIRE(all.empty());
		auto again = parse(print(*out));
		REQUIRE(again.ok());
		REQUIRE(print(*again.module) == print(*out));
	}
	return out;
}

VectorTarget target(VectorTarget::Isa isa) {
	VectorTarget t;
	t.isa = isa;
	switch (isa) {
	case VectorTarget::Isa::Neon:
		t.bytes = 16;
		break;
	case VectorTarget::Isa::Avx2:
		t.bytes = 32;
		break;
	default:
		t.bytes = 64;
		break;
	}
	return t;
}

void compare(const VectorKernel& kernel, const Module& original, const Module& changed, int runs) {
	std::mt19937_64 random(7);
	const auto result = nir::typeOf(original.signatures[original.functions[0].signature].result);
	for (int run = 0; run < runs; ++run) {
		KernelInput input(kernel, random, !kernel.noOverlap && run % 3 == 0);
		const auto before = input.memory;
		const uint64_t want = test::Evaluator(original).call("kernel", input.args);
		const auto after = input.memory;
		// (in place: the arguments point into the memory)
		std::copy(before.begin(), before.end(), input.memory.begin());
		const uint64_t got = test::Evaluator(changed).call("kernel", input.args);
		INFO("run " << run);
		REQUIRE((want == got || (result == TypeId::F64 && testing::sameWord(want, got))));
		REQUIRE(std::equal(after.begin(), after.end(), input.memory.begin(), testing::sameWord));
	}
}

} // namespace

TEST_CASE("vectorized loops compute what the original loops do", "[nir][vectorize]") {
	using Isa = VectorTarget::Isa;
	const auto isa = GENERATE(Isa::Avx512, Isa::Avx2, Isa::Neon);
	for (const auto& kernel : testing::vectorKernels()) {
		DYNAMIC_SECTION(kernel.name << " isa " << int(isa)) {
			const auto m = parseOk(kernel.body);
			passes::VectorizeConfig config;
			config.target = target(isa);
			config.noOverlap = config.groupUpdates = kernel.noOverlap;
			std::string notes;
			const auto vectorized = apply(passes::makeVectorizePass(config), m, &notes);
			INFO(notes);
			CHECK(notes.find(kernel.note) != std::string::npos);
			REQUIRE(vectorized.has_value() == kernel.vectorized);
			if (!vectorized) {
				continue;
			}
			INFO(print(*vectorized));
			compare(kernel, m, *vectorized, 150);
			// what the target lacks in scalar code, and all of it for a target without vectors
			if (const auto legal = apply(passes::makeLegalizeVectorsPass(config.target), *vectorized)) {
				INFO(print(*legal));
				compare(kernel, m, *legal, 60);
				REQUIRE_FALSE(apply(passes::makeLegalizeVectorsPass(config.target), *legal).has_value());
			}
			const auto scalar = apply(passes::makeLegalizeVectorsPass(VectorTarget {}), *vectorized);
			REQUIRE(scalar.has_value());
			for (const auto& inst : scalar->insts) {
				REQUIRE_FALSE(ext::vec::isVectorOp(inst.op));
			}
			INFO(print(*scalar));
			compare(kernel, m, *scalar, 60);
		}
	}
}

TEST_CASE("random loops compute what they did before", "[nir][vectorize]") {
	const char* wanted = std::getenv("NAUTILUS_VECTORIZE_LOOPS"); // more of them for a long run
	const uint64_t loops = wanted != nullptr ? std::strtoull(wanted, nullptr, 10) : 400;
	const std::array targets = {VectorTarget::Isa::Avx512, VectorTarget::Isa::Avx2, VectorTarget::Isa::Neon};
	uint64_t vectorizedLoops = 0;
	for (uint64_t seed = 0; seed < loops; ++seed) {
		const auto kernel = testing::RandomKernel(seed).make();
		INFO("seed " << seed << "\n" << kernel.body);
		const auto m = parseOk(kernel.body);
		passes::VectorizeConfig config;
		config.target = target(targets[seed % targets.size()]);
		const auto vectorized = apply(passes::makeVectorizePass(config), m, nullptr);
		if (!vectorized) {
			continue;
		}
		++vectorizedLoops;
		INFO(print(*vectorized));
		compare(kernel, m, *vectorized, 12);
		if (const auto legal = apply(passes::makeLegalizeVectorsPass(config.target), *vectorized)) {
			INFO(print(*legal));
			compare(kernel, m, *legal, 6);
		}
		const auto scalar = apply(passes::makeLegalizeVectorsPass(VectorTarget {}), *vectorized);
		REQUIRE(scalar.has_value());
		compare(kernel, m, *scalar, 6);
	}
	INFO(vectorizedLoops << " of " << loops << " loops were vectorized");
	REQUIRE(vectorizedLoops > loops / 3);
	SUCCEED();
}
