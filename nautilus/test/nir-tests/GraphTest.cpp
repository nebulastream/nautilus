// The graphs of `dump.graph` (docs/graphs.md).
#include "nautilus/nir/Graph.hpp"
#include "nautilus/nir/Parser.hpp"
#include <catch2/catch_all.hpp>
#include <string>
#include <string_view>

using namespace nautilus::nir;

namespace {

/// A loop that sums up 0..n-1.
constexpr std::string_view LOOP = R"(nir 1.0
func export @execute : (i64) -> i64 {
^b0(%0: i64):
  br ^b1(0:i64, 0:i64)
^b1(%2: i64, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3
^b2:
  %6 = add %3, %2
  %7 = add %2, 1:i64
  br ^b1(%7, %6)
^b3:
  ret %3
}
)";

Module parsed(std::string_view text) {
	auto result = parse(std::string(text));
	REQUIRE(result.ok());
	return std::move(*result.module);
}

size_t count(const std::string& text, std::string_view needle) {
	size_t n = 0;
	for (auto at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
		++n;
	}
	return n;
}

} // namespace

TEST_CASE("a control flow graph has a node per block and an edge per jump", "[nir][graph]") {
	const auto module = parsed(LOOP);
	SECTION("Graphviz") {
		const auto graph = printGraph(module, GraphFormat::Graphviz, false);
		INFO(graph);
		CHECK(graph.starts_with("digraph G {\n"));
		CHECK(graph.ends_with("}\n"));
		CHECK(count(graph, "{") == count(graph, "}"));
		CHECK(count(graph, "label=\"Block ") == 4);
		CHECK(count(graph, " -> ") == 4);
		CHECK(count(graph, "f0_b0 -> f0_b1 ") == 1);
		CHECK(count(graph, "f0_b1 -> f0_b2 [label=\"true\"") == 1);
		CHECK(count(graph, "f0_b1 -> f0_b3 [label=\"false\"") == 1);
		CHECK(count(graph, "f0_b2 -> f0_b1 ") == 1);
	}
	SECTION("Mermaid") {
		const auto graph = printGraph(module, GraphFormat::Mermaid, false);
		INFO(graph);
		CHECK(graph.starts_with("flowchart TD\n"));
		CHECK(count(graph, "[\"Block ") == 4);
		CHECK(count(graph, " --> ") == 4);
		CHECK(count(graph, "f0_b1 -- true --> f0_b2") == 1);
		CHECK(count(graph, "subgraph ") == count(graph, "end\n"));
		// the styles name the edges by position
		CHECK(count(graph, "linkStyle ") == 4);
		CHECK(count(graph, "linkStyle 3 ") == 1);
	}
}

TEST_CASE("a full graph also has a node per instruction and an edge per use", "[nir][graph]") {
	const auto module = parsed(LOOP);
	const auto graph = printGraph(module, GraphFormat::Graphviz, true);
	INFO(graph);
	CHECK(count(graph, "subgraph cluster_f0_g") == 4);
	CHECK(count(graph, "%0: i64\"") == 1); // a block argument
	CHECK(count(graph, "\"%6 = add %3, %2\"") == 1);
	CHECK(count(graph, "f0_i2 -> f0_i4 ") == 1);
	CHECK(count(graph, "f0_i4 -> f0_b") == 0); // the edges of a branch start at the branch, not at its condition
	CHECK(count(graph, "\"true\"") == 1);
	CHECK(count(graph, "\"false\"") == 1);
	CHECK(count(graph, "{") == count(graph, "}"));
}

TEST_CASE("the labels of a graph are escaped", "[nir][graph]") {
	// a function name may hold characters that end a label
	auto module = parsed(LOOP);
	module.functions[0].nameId = module.internName("a \"quoted\" <name>");
	CHECK(count(printGraph(module, GraphFormat::Graphviz, false), "label=\"a \\\"quoted\\\" <name>\"") == 1);
	CHECK(count(printGraph(module, GraphFormat::Mermaid, false), "[\"a #34;quoted#34; #60;name#62;\"]") == 1);
}
