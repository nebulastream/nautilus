// The C++ against the Lean models of verification/. The vectors in nautilus/test/data/lean-vectors are computed by the
// definitions that the proofs are about, so a difference here means that the C++ and its model have parted: fix the
// C++, or change the model and its proofs and regenerate (verification/README.md). They need no Lean to run.
#include "nautilus/compiler/backends/asmjit/ConstantDivision.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <bit>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>

using namespace nautilus::nir;

namespace {

std::string readVectors(const std::string& name) {
	std::ifstream in(std::string(LEAN_VECTOR_DIR) + "/" + name);
	INFO(name);
	REQUIRE(in.good());
	std::ostringstream text;
	text << in.rdbuf();
	return text.str();
}

Module parseOk(const std::string& text) {
	auto r = parse(text);
	std::string all;
	if (r.error) {
		all += r.error->str() + "\n";
	}
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

/// The functions of a module in text form, without the comments between them.
std::vector<std::string> functionsOf(const std::string& text) {
	std::vector<std::string> functions;
	std::istringstream in(text);
	std::string line;
	bool inside = false;
	while (std::getline(in, line)) {
		if (line.starts_with("func ")) {
			functions.emplace_back();
			inside = true;
		}
		if (inside) {
			functions.back() += line + "\n";
		}
		if (line == "}") {
			inside = false;
		}
	}
	return functions;
}

/// The lines of a table as words; `=` separates the operands from the expected result.
struct Row {
	std::string line;
	std::vector<std::string> operands, expected;

	uint64_t operand(size_t i) const {
		return std::stoull(operands.at(i), nullptr, 0);
	}
	uint64_t result(size_t i) const {
		return std::stoull(expected.at(i), nullptr, 0);
	}
};

std::vector<Row> readTable(const std::string& name) {
	std::vector<Row> rows;
	std::istringstream in(readVectors(name));
	std::string line;
	while (std::getline(in, line)) {
		if (line.empty() || line[0] == '#') {
			continue;
		}
		Row row;
		row.line = line;
		std::istringstream words(line);
		std::string word;
		bool afterEquals = false;
		while (words >> word) {
			if (word == "=") {
				afterEquals = true;
			} else {
				(afterEquals ? row.expected : row.operands).push_back(word);
			}
		}
		rows.push_back(std::move(row));
	}
	return rows;
}

TypeId typeOfWidth(uint64_t width) {
	switch (width) {
	case 1:
		return TypeId::Bool;
	case 8:
		return TypeId::I8;
	case 16:
		return TypeId::I16;
	case 32:
		return TypeId::I32;
	default:
		return TypeId::I64;
	}
}

/// One line of arithmetic.txt: the operation and its type, the width of the operands, and their bits. A name that ends
/// in `.f32` or `.f64` is on floats, or for a cast from an integer, to them.
struct Arithmetic {
	std::string name;
	bool fromFloat = false;
	TypeId type = TypeId::Void; ///< of the operands
	TypeId to = TypeId::Void;   ///< of the result of a cast

	explicit Arithmetic(const Row& row) : name(row.operands.at(0)), type(typeOfWidth(row.operand(1))) {
		const bool isFloat = name.ends_with(".f32") || name.ends_with(".f64");
		const auto floatOf = [](uint64_t width) {
			return width == 32 ? TypeId::F32 : TypeId::F64;
		};
		const bool toFloat = name.starts_with("cast.sitofp") || name.starts_with("cast.uitofp") ||
		                     name.starts_with("cast.fpext") || name.starts_with("cast.fptrunc");
		fromFloat = isFloat && !name.starts_with("cast.sitofp") && !name.starts_with("cast.uitofp");
		if (isFloat) {
			name.resize(name.size() - 4);
		}
		if (fromFloat) {
			type = floatOf(row.operand(1));
		}
		if (name.starts_with("cast.")) {
			const auto dot = name.rfind('.');
			const auto width = std::stoull(name.substr(dot + 1));
			to = toFloat ? floatOf(width) : typeOfWidth(width);
			name.resize(dot);
		}
	}

	std::optional<uint64_t> evaluate(const Row& row) const {
		using namespace semantics;
		static const std::map<std::string, std::pair<Op, uint8_t>> binary {
		    {"add", {Op::Add, 0}},   {"sub", {Op::Sub, 0}},   {"mul", {Op::Mul, 0}},   {"band", {Op::BAnd, 0}},
		    {"bor", {Op::BOr, 0}},   {"bxor", {Op::BXor, 0}}, {"and", {Op::And, 0}},   {"or", {Op::Or, 0}},
		    {"shl", {Op::Shl, 0}},   {"shr.s", {Op::Shr, 0}}, {"shr.u", {Op::Shr, 1}}, {"div.s", {Op::Div, 0}},
		    {"div.u", {Op::Div, 1}}, {"rem.s", {Op::Rem, 0}}, {"rem.u", {Op::Rem, 1}}, {"div", {Op::Div, 0}},
		    {"rem", {Op::Rem, 0}},
		};
		static const std::map<std::string, uint8_t> predicates {{"eq", 0}, {"ne", 1}, {"lt", 2},
		                                                        {"le", 3}, {"gt", 4}, {"ge", 5}};
		static const std::map<std::string, uint8_t> casts {{"cast.sext", 0},   {"cast.zext", 1},   {"cast.trunc", 2},
		                                                   {"cast.sitofp", 3}, {"cast.uitofp", 4}, {"cast.fptosi", 5},
		                                                   {"cast.fptoui", 6}, {"cast.fpext", 7},  {"cast.fptrunc", 8}};
		const uint64_t a = row.operand(2);
		if (auto op = binary.find(name); op != binary.end()) {
			return evalBinary(op->second.first, op->second.second, type, a, row.operand(3));
		}
		if (name == "not" || name == "bnot") {
			return evalUnary(name == "not" ? Op::Not : Op::BNot, type, a);
		}
		if (name.starts_with("cmp.")) {
			const uint8_t isUnsigned = name.size() > 6 && name.back() == 'u' ? 8 : 0;
			return evalCompare(predicates.at(name.substr(4, 2)) | isUnsigned, a, row.operand(3), type);
		}
		return evalCast(casts.at(name), a, type, to);
	}
};

bool isNan(uint64_t bits) {
	return std::isnan(std::bit_cast<double>(bits)) ||
	       (bits <= 0xFFFFFFFF && std::isnan(std::bit_cast<float>(static_cast<uint32_t>(bits))));
}

} // namespace

TEST_CASE("the conversion makes of straight-line code what its Lean model does", "[nir][lean]") {
	const auto source = parseOk(readVectors("conversion.pressa.nir"));
	const auto actual = functionsOf(print(nautilus::conversion::convert(source, {}, nullptr)));
	const auto expected = functionsOf(readVectors("conversion.ssa.nir"));
	const auto original = functionsOf(readVectors("conversion.pressa.nir"));
	REQUIRE(expected.size() >= 800);
	REQUIRE(original.size() == expected.size());
	REQUIRE(actual.size() == expected.size());
	for (size_t i = 0; i < expected.size(); ++i) {
		INFO(original[i]);
		CHECK(actual[i] == expected[i]);
	}
}

TEST_CASE("the constant evaluator computes what the Lean semantics defines", "[nir][lean]") {
	const auto rows = readTable("arithmetic.txt");
	REQUIRE(rows.size() >= 2700);
	for (const auto& row : rows) {
		INFO(row.line);
		const auto actual = Arithmetic(row).evaluate(row);
		if (row.expected.at(0) == "throws") {
			CHECK_FALSE(actual.has_value());
		} else if (row.expected.at(0) == "nan") {
			REQUIRE(actual.has_value());
			CHECK(isNan(*actual));
		} else {
			REQUIRE(actual.has_value());
			CHECK(*actual == row.result(0));
		}
	}
}

TEST_CASE("the multipliers of constant divisions are those of the Lean model", "[nir][lean]") {
	using namespace nautilus::compiler::asmjit;
	const auto rows = readTable("multipliers.txt");
	REQUIRE(rows.size() >= 600);
	for (const auto& row : rows) {
		INFO(row.line);
		const uint64_t divisor = row.operand(1);
		if (row.operands[0] == "narrow") {
			const auto magic = narrowMagic(divisor, static_cast<unsigned>(row.operand(2)), row.operand(3) != 0);
			CHECK(magic.multiplier == row.result(0));
			CHECK(magic.shift == row.result(1));
			CHECK(magic.fits == (row.result(2) != 0));
		} else {
			const auto magic = row.operands[0] == "unsigned" ? unsignedMagic(divisor) : signedMagic(divisor);
			CHECK(magic.multiplier == row.result(0));
			CHECK(magic.shift == row.result(1));
			CHECK(magic.add == (row.result(2) != 0));
		}
	}
}
