// The names of native addresses, by which images refer to them (docs/engine.md, "Symbols").
#include "nautilus/Engine.hpp"
#include "nautilus/Symbols.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>

using namespace nautilus;
using Catch::Matchers::Message;

namespace {
int first = 0, second = 0;
} // namespace

TEST_CASE("a symbol table maps names to addresses and back", "[symbols]") {
	SymbolTable table;
	table.add("first", &first);
	table.add("first", &first); // the same again changes nothing
	table.add("second", &second);
	CHECK(table.size() == 2);
	CHECK(table.name(&first) == "first");
	CHECK(table.find("second") == &second);
	CHECK(table.name(&table) == std::nullopt);
	CHECK(table.find("third") == nullptr);

	// what an engine gets sees later additions
	const auto namer = table.namer();
	const auto resolver = table.resolver();
	table.add("table", &table);
	CHECK(namer(&table) == "table");
	CHECK(resolver("table") == &table);
}

TEST_CASE("a symbol table keeps one name per address and one address per name", "[symbols]") {
	SymbolTable table;
	table.add("first", &first);
	CHECK_THROWS_MATCHES(table.add("first", &second), std::invalid_argument,
	                     Message("the symbol name 'first' is registered with another address"));
	CHECK_THROWS_MATCHES(table.add("other", &first), std::invalid_argument,
	                     Message("the address of 'other' is registered as 'first'"));
	CHECK_THROWS_MATCHES(table.add("", &second), std::invalid_argument,
	                     Message("a symbol needs a name and an address"));
	CHECK_THROWS_MATCHES(table.add("null", nullptr), std::invalid_argument,
	                     Message("a symbol needs a name and an address"));
	CHECK(table.size() == 1);
	CHECK(table.name(&first) == "first");
}

#if defined(__unix__) || defined(__APPLE__)
TEST_CASE("the dynamic symbols of the process name their addresses", "[symbols]") {
	const auto resolver = dlSymbolResolver();
	const auto namer = dlSymbolNamer();
	void* address = resolver("getenv");
	REQUIRE(address != nullptr);
	const auto name = namer(address);
	REQUIRE(name.has_value());
	CHECK(resolver(*name) == address); // getenv can have an alias, but the name leads back
	CHECK(resolver("nautilus_no_such_symbol") == nullptr);
	CHECK(namer(static_cast<char*>(address) + 1) == std::nullopt); // inside of the function
	CHECK(namer(&first) == std::nullopt);                          // of internal linkage
}
#endif

#ifdef ENABLE_TRACING
TEST_CASE("an engine takes its symbols before it compiles", "[symbols]") {
	SymbolTable table;
	engine::NautilusEngine engine;
	engine.setSymbolNamer(table.namer());
	engine.setSymbolResolver(table.resolver());
	auto f = engine.registerFunction(+[](val<int> x) -> val<int> { return x + 1; });
	CHECK(f(1) == 2);
	CHECK_THROWS_AS(engine.setSymbolNamer(table.namer()), std::logic_error);
	CHECK_THROWS_AS(engine.setSymbolResolver(table.resolver()), std::logic_error);
}
#endif
