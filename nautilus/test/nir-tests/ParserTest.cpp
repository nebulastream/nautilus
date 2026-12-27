#include "TestModules.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include <catch2/catch_all.hpp>

using namespace nautilus::nir;

namespace {

ParseResult parseOk(const std::string& text) {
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
	return r;
}

DiagCode errorOf(const std::string& text) {
	auto r = parse(text);
	INFO(text);
	REQUIRE(r.error.has_value());
	return r.error->code;
}

const char* const example1 = R"(nir 1.0

func export @divideFirst : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  %2 = cmp.lt.s %1, 0:i64
  condbr %2, ^b1, ^b2(%1) prob 429496729
^b1:
  ret 0:i64
^b2(%5: i64):
  %6 = load %0 : i64
  %7 = div.s.checked %6, %5 unwind caller
  ret %7
}
)";

const char* const example2 = R"(nir 1.0
module "nes.q1"
pointer #p0 = callee symbol "process"
pointer #p1 = thunk symbol "process$thunk"
pointer #p2 = destructor symbol "Buffer::~Buffer"
callee #c0 = external #p0 : (ptr) -> i64
callee #c1 = external #p2 : (ptr) -> void attrs(noUnwind)

func export @run : (ptr) -> i64 {
  alloca 16 align 8
^b0(%0: ptr):
  %1 = alloca 0
  %2 = call #c0(%1) unwind ^b1 thunk #p1
  call #c1(%1)
  ret %2
^b1 pad:
  call #c1(%1)
  resume
}
)";

} // namespace

TEST_CASE("the spec examples parse, verify and print back unchanged", "[nir][parser]") {
	for (auto* text : {example1, example2}) {
		auto r = parseOk(text);
		REQUIRE(print(*r.module) == text);
	}
}

TEST_CASE("print(parse(print(m))) equals print(m)", "[nir][parser][roundtrip]") {
	Module m;
	test::buildAllSSA(m);
	test::buildPreSSA(m);
	m.module.nameId = m.internName("all");
	auto text = print(m);
	auto r = parseOk(text);
	REQUIRE(print(*r.module) == text);
	// the parsed module has the same instructions, blocks and functions
	REQUIRE(r.module->functions.size() == m.functions.size());
	REQUIRE(r.module->insts.size() == m.insts.size());
	REQUIRE(r.module->blocks.size() == m.blocks.size());
	REQUIRE(r.module->callees.size() == m.callees.size());
	REQUIRE(r.module->callees[0].kind == m.callees[0].kind);
	REQUIRE(r.module->pointers == m.pointers);
	REQUIRE(r.module->module.processToken != 0); // the module has ProcessLocal pointers
}

TEST_CASE("pre-SSA modules keep ids, blocks and block lists", "[nir][parser][roundtrip]") {
	Module m;
	test::buildPreSSA(m);
	auto r = parseOk(print(m));
	REQUIRE(r.module->insts.size() == m.insts.size());
	for (size_t i = 0; i < m.insts.size(); ++i) {
		auto& x = r.module->insts[i];
		auto& y = m.insts[i];
		REQUIRE(x.op == y.op);
		REQUIRE(x.type == y.type);
		REQUIRE(x.flags == y.flags);
		REQUIRE(x.a == y.a);
	}
	auto& a = r.module->blocks;
	auto& b = m.blocks;
	REQUIRE(a.size() == b.size());
	for (size_t i = 0; i < a.size(); ++i) {
		REQUIRE(a[i].count == b[i].count);
		for (uint32_t k = 0; k < a[i].count; ++k) {
			REQUIRE(r.module->extra[a[i].first + k] == m.extra[b[i].first + k]);
		}
	}
}

TEST_CASE("pre-SSA ids may be out of order across blocks", "[nir][parser]") {
	auto r = parseOk(R"(nir 1.0
func pressa @f : (i64) -> i64 {
^b0(%0: i64):
  [4] br ^b1
^b1:
  %1 = var %0
  [2] assign %1, %0
  [3] ret %1
}
)");
	REQUIRE(r.module->insts.size() == 5);
	REQUIRE(r.module->insts[4].op == static_cast<uint16_t>(Op::Br));
}

TEST_CASE("literals are interpreted by their type", "[nir][parser]") {
	auto r = parseOk(R"(nir 1.0
func @f : () -> void {
^b0:
  %0 = add 255:i8, 0x7f:i8
  %1 = add -128:i8, 1:i8
  %2 = add 1.5:f64, 0x1.8p+1:f64
  %3 = add 3:f32, -0:f32
  %4 = fneg inf:f64
  %5 = fneg -nan(0x1):f32
  %6 = and true:bool, false:bool
  %7 = add 1e-3:f64, 1:f64
  %8 = add 18446744073709551615:i64, -9223372036854775808:i64
  ret
}
)");
	auto& m = *r.module;
	auto bits = [&](Ref ref) {
		return m.consts.record(ref).bits;
	};
	REQUIRE(bits(m.insts[0].a) == 0xFF);
	REQUIRE(bits(m.insts[1].a) == 0x80);
	REQUIRE(bits(m.insts[2].b) == std::bit_cast<uint64_t>(3.0));
	REQUIRE(bits(m.insts[3].b) == 0x80000000u); // -0.0f
	REQUIRE(bits(m.insts[4].a) == 0x7FF0000000000000ull);
	REQUIRE(bits(m.insts[5].a) == 0xFF800001u);
	REQUIRE(bits(m.insts[8].a) == ~0ull);
	// printing normalizes
	REQUIRE(print(m).find("add -1:i8, 127:i8") != std::string::npos);
}

TEST_CASE("NIR-P001 lexical errors", "[nir][parser]") {
	REQUIRE(errorOf("nir 1.0\n$$") == DiagCode::P002); // $ starts a name
	REQUIRE(errorOf("nir 1.0 \x01") == DiagCode::P001);
	REQUIRE(errorOf("nir 1.0\nmodule \"abc") == DiagCode::P001);
	REQUIRE(errorOf("nir 1.0\nmodule \"a\\q\"") == DiagCode::P001);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n %0 = add 1:i64, 1:i64 \n  ret\n}\n^") == DiagCode::P001);
	REQUIRE(errorOf("nir 1.0\ndata #d0 align 1 = x\"0\"") == DiagCode::P001);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  %0 = add 1:i64[bogus], 1:i64\n  ret\n}\n") ==
	        DiagCode::P001);
}

TEST_CASE("NIR-P002 syntax errors", "[nir][parser]") {
	REQUIRE(errorOf("") == DiagCode::P002);
	REQUIRE(errorOf("nir 2.0") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.1") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.99999999999999999999") == DiagCode::P002); // found by the fuzzer: stoi threw
	REQUIRE(errorOf("nir 1.") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.x") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  frobnicate\n}\n") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  ret\n") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n}\n") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.0\ncallee #c0 = internal @f : ()") == DiagCode::P002);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  %0 = ret\n}\n") == DiagCode::P002);
}

TEST_CASE("NIR-P003 undefined or out-of-order references", "[nir][parser]") {
	REQUIRE(errorOf("nir 1.0\ncallee #c1 = external #p0 : () -> void") == DiagCode::P003);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  br ^b5\n}\n") == DiagCode::P003);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b1:\n  ret\n}\n") == DiagCode::P003);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  call #c3()\n  ret\n}\n") == DiagCode::P003);
	REQUIRE(errorOf("nir 1.0\ncallee #c0 = internal @missing : () -> void") == DiagCode::P003);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  %0 = add %9, 1:i64\n  ret\n}\n") == DiagCode::P003);
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  %0 = ptr.const #p4\n  ret\n}\n") == DiagCode::P003);
}

TEST_CASE("NIR-P004 printed ids match positions", "[nir][parser]") {
	REQUIRE(errorOf("nir 1.0\nfunc @f : () -> void {\n^b0:\n  %5 = add 1:i64, 1:i64\n  ret\n}\n") == DiagCode::P004);
	REQUIRE(errorOf("nir 1.0\nfunc pressa @f : () -> void {\n^b0:\n  [1] ret\n}\n") == DiagCode::P004);
	REQUIRE(errorOf("nir 1.0\nfunc pressa @f : () -> void {\n^b0:\n  [0] ret\n  [0] ret\n}\n") == DiagCode::P004);
	auto ok = parse("nir 1.0\nfunc @f : () -> void {\n^b0:\n  [0] ret\n}\n");
	REQUIRE(ok.ok()); // [N] is accepted for void SSA instructions if it equals the position
}

TEST_CASE("NIR-P006 literals out of range", "[nir][parser]") {
	auto body = [](const std::string& lit) {
		return "nir 1.0\nfunc @f : () -> void {\n^b0:\n  %0 = add " + lit + ", " + lit + "\n  ret\n}\n";
	};
	REQUIRE(errorOf(body("256:i8")) == DiagCode::P006);
	REQUIRE(errorOf(body("-129:i8")) == DiagCode::P006);
	REQUIRE(errorOf(body("18446744073709551616:i64")) == DiagCode::P006);
	REQUIRE(errorOf(body("1.5:i32")) == DiagCode::P006);
	REQUIRE(errorOf(body("1:bool")) == DiagCode::P006);
	REQUIRE(errorOf(body("0:ptr")) == DiagCode::P006);
	REQUIRE(errorOf(body("nan(0x0):f64")) == DiagCode::P006);
	REQUIRE(errorOf(body("nan(0x1000000):f32")) == DiagCode::P006);
	REQUIRE(errorOf(body("abc:f64")) == DiagCode::P002);
}

TEST_CASE("the verifier runs on parsed modules", "[nir][parser]") {
	auto r = parse("nir 1.0\nfunc @f : () -> i64 {\n^b0:\n  ret\n}\n");
	REQUIRE_FALSE(r.error);
	REQUIRE_FALSE(r.ok());
	REQUIRE(r.verifierDiagnostics[0].code == DiagCode::V010);
	ParseOptions o;
	o.verify = false;
	REQUIRE(parse("nir 1.0\nfunc @f : () -> i64 {\n^b0:\n  ret\n}\n", o).ok());
}

TEST_CASE("comments and whitespace are insignificant", "[nir][parser]") {
	auto r = parseOk("nir 1.0 ; header\nmodule \"m\"\n\nfunc @f : () -> void { ^b0: ret } ; done\n");
	REQUIRE(print(*r.module) == "nir 1.0\nmodule \"m\"\n\nfunc @f : () -> void {\n^b0:\n  ret\n}\n");
}

namespace {

/// The error of a text as `NIR-P002 at 3:7: message`, empty if there is none.
std::string messageOf(const std::string& text) {
	auto r = parse(text);
	return r.error ? r.error->str() : std::string();
}

struct Rejected {
	const char* text;
	const char* error; ///< with the place: line and column of the token that is wrong
};

} // namespace

TEST_CASE("a lexical error names its place and its reason", "[nir][parser]") {
	const auto& [text, error] = GENERATE(values<Rejected>({
	    {"nir 1.0\ncallee #c = external", "NIR-P001 at 2:8: a decimal number is expected"},
	    {"nir 1.0\ncallee #c4294967296", "NIR-P001 at 2:8: number out of range"},
	    {"nir 1.0\ncallee #x0", "NIR-P001 at 2:8: unknown reference kind"},
	    {"nir 1.0\ndata #d0 align 1 = x\"0g\"", "NIR-P001 at 2:20: bytes contain a character that is not a hex digit"},
	    {"nir 1.0\nfunc @1", "NIR-P001 at 2:6: a function name is expected after @"},
	    {"nir 1.0\nbinding #b0 = \"b\" : !simd.vec<i32,4", "NIR-P001 at 2:21: an unterminated extension type"},
	    {"nir 1.0\nbinding #b0 = \"b\" : !simd.vec<i32, 4>", "NIR-P001 at 2:21: an unterminated extension type"},
	    {"nir 1.0\nret nan(0x1", "NIR-P001 at 2:5: unterminated nan literal"},
	    {"nir 1.0\nret nan(0x1)", "NIR-P001 at 2:5: a literal needs a type"},
	    {"nir 1.0\nret -nan(0x1", "NIR-P001 at 2:5: unterminated nan literal"},
	    {"nir 1.0\nret -nan(0x1)", "NIR-P001 at 2:5: a literal needs a type: -nan(0x1):type"},
	    {"nir 1.0\nret -inf", "NIR-P001 at 2:5: a literal needs a type: -inf:type"},
	}));
	CAPTURE(text);
	CHECK(messageOf(text) == error);
}

TEST_CASE("an error in a declaration names its place and its reason", "[nir][parser]") {
	const auto& [declaration, error] = GENERATE(values<Rejected>({
	    {"module 1", "NIR-P002 at 2:8: a string is expected"},
	    {"region #r0", "NIR-P002 at 2:1: 'region' is not a declaration (debug locations and regions come later)"},
	    {"import #i0 = 7", "NIR-P002 at 2:14: a string is expected"},
	    {"import 0 = \"m\"", "NIR-P002 at 2:8: a #iN reference is expected"},
	    {"pointer #c0 = callee local 1", "NIR-P002 at 2:9: a #pN reference is expected"},
	    {"pointer #p0 = function local 1", "NIR-P002 at 2:15: a pointer kind is expected"},
	    {"pointer #p0 = callee global 1", "NIR-P002 at 2:22: local, symbol or image is expected"},
	    {"pointer #p0 = callee local \"f\"", "NIR-P002 at 2:28: a number is expected"},
	    {"pointer #p0 = callee local 1.5", "NIR-P002 at 2:28: an unsigned integer is expected"},
	    {"pointer #p0 = callee image \"id\" 4", "NIR-P002 at 2:33: '+' is expected"},
	    {"binding #b0 = \"b\" : i7 size 8 align 8", "NIR-P002 at 2:21: a type is expected"},
	    {"binding #b0 = \"b\" : i64 align 8", "NIR-P002 at 2:25: 'size' is expected"},
	    {"data #d0 align 1 = \"00\"", "NIR-P002 at 2:20: bytes are expected"},
	    {"data #d0 align 3 = x\"00\"", "NIR-P002 at 2:1: the alignment of a data object is a power of two up to 4096"},
	    {"data #d0 align 4294967304 = x\"00\"", "NIR-P002 at 2:16: a number below 4294967296 is expected"},
	    {"binding #b0 = \"b\" : i64 size 4294967304 align 8",
	     "NIR-P002 at 2:30: a number below 4294967296 is expected"},
	    {"binding #b0 = \"b\" : i64 size 8 align 0x100000008",
	     "NIR-P002 at 2:38: a number below 4294967296 is expected"},
	    {"data #d0 align 8192 = x\"00\"",
	     "NIR-P002 at 2:1: the alignment of a data object is a power of two up to 4096"},
	    {"callee #c0 = internal \"f\" : () -> void", "NIR-P002 at 2:23: a function name is expected"},
	    {"callee #c0 = external #c0 : () -> void", "NIR-P002 at 2:23: a #pN reference is expected"},
	    {"callee #c0 = indirect #p0 : () -> void",
	     "NIR-P002 at 2:14: internal, external, imported or intrinsic is expected"},
	    {"pointer #p0 = callee local 1\ncallee #c0 = external #p0 : () -> void attrs(pure)",
	     "NIR-P002 at 3:46: an attribute name is expected"},
	    {"callee #c0 = imported #i2 : () -> void", "NIR-P003 at 2:23: the import #i2 is not declared"},
	}));
	CAPTURE(declaration);
	CHECK(messageOf(std::string("nir 1.0\n") + declaration) == error);
}

TEST_CASE("an error in a function names its place and its reason", "[nir][parser]") {
	const auto& [function, error] = GENERATE(values<Rejected>({
	    {"func f : () -> void {\n^b0:\n  ret\n}", "NIR-P002 at 2:6: a function name is expected"},
	    {"func @f : () -> void {\n^b0:\n  ret\n}\nmodule \"late\"",
	     "NIR-P002 at 6:1: a declaration or function is expected"},
	    {"func @f : () -> void {\n^b0(x):\n  ret\n}", "NIR-P002 at 3:5: a block argument is %N: type"},
	    {"func pressa @f : () -> void {\n^b0:\n  [0] br ^b1\n^b1(%1: i64):\n  [2] ret\n}",
	     "NIR-P002 at 5:5: only block ^b0 of a pre-SSA function has arguments (the parameters)"},
	    {"func pressa @f : () -> void {\n^b0:\n  [x] ret\n}", "NIR-P002 at 4:4: an instruction id is expected"},
	    {"func @f : () -> void {\n^b0:\n  7\n}", "NIR-P002 at 4:3: an instruction is expected"},
	    {"func pressa @f : () -> void {\n^b0:\n  [4294967296] ret\n}",
	     "NIR-P002 at 4:4: a number below 4294967296 is expected"},
	    {"func @f : () -> void {\n  alloca 4294967304 align 8\n^b0:\n  ret\n}",
	     "NIR-P002 at 3:10: a number below 4294967296 is expected"},
	    {"func @f : () -> void {\n  alloca 8 align 4294967304\n^b0:\n  ret\n}",
	     "NIR-P002 at 3:18: a number below 4294967296 is expected"},
	    // a value that nothing defines, in a function that is complete otherwise
	    {"func @f : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = select true:bool, %0, %9\n  ret %1\n}",
	     "NIR-P003 at 4:30: %9 is not defined"},
	}));
	CAPTURE(function);
	CHECK(messageOf(std::string("nir 1.0\n") + function) == error);
}

TEST_CASE("an error in an instruction names its place and its reason", "[nir][parser]") {
	// the instruction is line 4 and begins in column 3; %0 is an i64
	const auto& [instruction, error] = GENERATE(values<Rejected>({
	    {"add %0, 1:i64", "NIR-P002 at 4:3: an instruction with a result is written %N = ..."},
	    {"[1] add %0, 1:i64", "NIR-P002 at 4:7: an instruction with a result is written %N = ..."},
	    {"%1 = store %0, 1:i64", "NIR-P002 at 4:8: an instruction without a result has no %N ="},
	    {"%1 = add %0 1:i64", "NIR-P002 at 4:15: ',' is expected"},
	    {"%1 = add %0, ^b0", "NIR-P002 at 4:16: an operand (%N or a constant) is expected"},
	    {"%1 = add %0, 1:i7", "NIR-P002 at 4:16: unknown constant type 'i7'"},
	    {"%1 = add %0, 1:void", "NIR-P002 at 4:16: unknown constant type 'void'"},
	    {"%1 = add %0, 1:!no.such", "NIR-P002 at 4:16: unknown constant type '!no.such'"},
	    {"%1 = add 1..5:f64, 1:f64", "NIR-P006 at 4:12: not a float literal: 1..5"},
	    {"%1 = add 1..5:f32, 1:f32", "NIR-P006 at 4:12: not a float literal: 1..5"},
	    {"%1 = add nan(0x1zz):f64, 1:f64",
	     "NIR-P006 at 4:12: nan(0x...) needs a non-zero significand that fits the type"},
	    {"%1 = add -nan(0x1 ):f32, 1:f32",
	     "NIR-P006 at 4:12: nan(0x...) needs a non-zero significand that fits the type"},
	    {"%1 = add -nan:f64, 1:f64", "NIR-P006 at 4:12: not a float literal: -nan"},
	    {"%1 = add -infinity:f32, 1:f32", "NIR-P006 at 4:12: not a float literal: -infinity"},
	    {"%1 = divide %0, 3:i64", "NIR-P002 at 4:8: unknown instruction 'divide'"},
	    {"%1 = remainder.u %0, 3:i64", "NIR-P002 at 4:8: unknown instruction 'remainder.u'"},
	    {"%1 = div.s.fast %0, 3:i64", "NIR-P002 at 4:8: unknown instruction 'div.s.fast'"},
	    {"%1 = rem.checked %0, 3:i64", "NIR-P002 at 4:8: unknown instruction 'rem.checked'"},
	    {"%1 = div.checked.u %0, 3:i64", "NIR-P002 at 4:8: unknown instruction 'div.checked.u'"},
	    {"%1 = alloca 4294967296", "NIR-P002 at 4:15: a number below 4294967296 is expected"},
	    {"condbr true:bool, ^b0, ^b0 prob 4294967296", "NIR-P002 at 4:35: a number below 4294967296 is expected"},
	    {"%1 = cmp.above %0, %0", "NIR-P002 at 4:8: unknown comparison predicate"},
	    {"%1 = cmp.lt.x %0, %0", "NIR-P002 at 4:8: a comparison suffix is .s or .u"},
	    {"%1 = cast.widen %0 : i64", "NIR-P002 at 4:8: unknown cast kind"},
	    {"%1 = load %0 : i64 align 3", "NIR-P002 at 4:28: an alignment is a power of two from 1 to 4096"},
	    {"%1 = load %0 : i64 align 8192", "NIR-P002 at 4:28: an alignment is a power of two from 1 to 4096"},
	    {"assign 1:i64, %0", "NIR-P002 at 4:10: a variable (%N) is expected"},
	    {"assign %7, %0", "NIR-P003 at 4:10: %7 is not defined"},
	    {"br 0", "NIR-P002 at 4:6: a block reference is expected"},
	    {"condbr true:bool, ^b0, ^b0 prob x", "NIR-P002 at 4:35: a probability is expected"},
	    {"condbr true:bool, ^b0, ^b0 prob 1.5", "NIR-P006 at 4:35: a probability fraction is in [0, 1]"},
	    {"jump ^b0", "NIR-P002 at 4:3: unknown instruction 'jump'"},
	}));
	CAPTURE(instruction);
	CHECK(messageOf(std::string("nir 1.0\nfunc @f : (i64) -> void {\n^b0(%0: i64):\n  ") + instruction +
	                "\n  ret\n}\n") == error);
}
