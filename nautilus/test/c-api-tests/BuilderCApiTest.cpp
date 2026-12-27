#include "CApiTestUtil.hpp"
#include <catch2/generators/catch_generators.hpp>
#include <functional>

/// What the builder rejects, and what it records.
namespace nautilus::capi::test {

namespace {

constexpr NautilusValue INVALID {0, 0};

struct Fixture {
	Module module {nautilus_module_create()};
	/// i64 f(i64, bool)
	NautilusFunctionRef f = addFunction(module, "f", NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_BOOL});
	NautilusValue x = nautilus_build_param(f, 0);
	NautilusValue flag = nautilus_build_param(f, 1);

	NautilusValue i64(int64_t value) {
		return nautilus_build_int(f, NAUTILUS_TYPE_I64, value);
	}
	/// Finishing @p f reports the first error, which has this status and this text in its message.
	void requireError(NautilusStatus status, const std::string& text) {
		CHECK(nautilus_last_error_code() == status);
		// a failed function ignores what follows
		CHECK_FALSE(nautilus_value_is_valid(nautilus_build_param(f, 0)));
		CHECK(nautilus_build_return(f, x) == status);
		CHECK(nautilus_function_finish(f) == status);
		CHECK(nautilus_function_finish(f) == status);
		CHECK(nautilus_last_error_code() == status);
		INFO(lastError());
		CHECK(lastError().find("function 'f': ") == 0);
		CHECK(lastError().find(text) != std::string::npos);
		NautilusString printed;
		CHECK(nautilus_module_print(module.get(), &printed) == status);
	}
};

} // namespace

TEST_CASE("C API: a module is recorded once, without snapshots of the control flow", "[c-api]") {
	Fixture t;
	const auto variable = nautilus_build_variable(t.f, t.x);
	REQUIRE(nautilus_begin_if(t.f, t.flag) == NAUTILUS_OK);
	REQUIRE(nautilus_build_assign(t.f, variable, t.i64(7)) == NAUTILUS_OK);
	REQUIRE(nautilus_end_if(t.f) == NAUTILUS_OK);
	REQUIRE(nautilus_build_return(t.f, variable) == NAUTILUS_OK);
	CHECK(nautilus_value_type(t.f, variable) == NAUTILUS_TYPE_I64);
	CHECK(nautilus_value_type(t.f, t.flag) == NAUTILUS_TYPE_BOOL);
	CHECK(nautilus_value_type(t.f, INVALID) == NAUTILUS_TYPE_VOID);
	NautilusString printed;
	CHECK(nautilus_module_print(t.module.get(), &printed) == NAUTILUS_ERROR_INVALID_STATE); // not finished
	REQUIRE(nautilus_function_finish(t.f) == NAUTILUS_OK);
	CHECK(nautilus_function_finish(t.f) == NAUTILUS_OK);
	REQUIRE(nautilus_module_print(t.module.get(), &printed) == NAUTILUS_OK);
	const std::string text(printed.data, printed.length);
	nautilus_string_dispose(printed);
	INFO(text);
	CHECK(text.find("@f") != std::string::npos);
	CHECK(text.find("condbr") != std::string::npos);
	// finished functions and written-out modules take nothing more, and stay valid
	CHECK_FALSE(nautilus_value_is_valid(t.i64(1)));
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_STATE);
	CHECK(nautilus_function_finish(t.f) == NAUTILUS_OK);
	CHECK(addFunction(t.module, "g", NAUTILUS_TYPE_VOID, {}) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_STATE);
}

TEST_CASE("C API: functions are declared with valid names and types", "[c-api]") {
	Fixture t;
	CHECK(addFunction(t.module, "f", NAUTILUS_TYPE_VOID, {}) == nullptr);
	CHECK(addFunction(t.module, "", NAUTILUS_TYPE_VOID, {}) == nullptr);
	CHECK(addFunction(t.module, "g", 13, {}) == nullptr);
	CHECK(addFunction(t.module, "g", -1, {}) == nullptr);
	CHECK(addFunction(t.module, "g", NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_VOID}) == nullptr);
	CHECK(addFunction(t.module, "g", NAUTILUS_TYPE_VOID, {}, 2) == nullptr);
	CHECK(nautilus_module_add_function(t.module.get(), {"a\0b", 3}, NAUTILUS_TYPE_VOID, nullptr, 0, 0) == nullptr);
	CHECK(nautilus_module_add_function(t.module.get(), str("g"), NAUTILUS_TYPE_VOID, nullptr, 1, 0) == nullptr);
	CHECK(nautilus_module_add_function(nullptr, str("g"), NAUTILUS_TYPE_VOID, nullptr, 0, 0) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	// none of them reserved the name
	CHECK(addFunction(t.module, "g", NAUTILUS_TYPE_VOID, {}) != nullptr);
}

TEST_CASE("C API: operands are checked", "[c-api]") {
	struct Case {
		const char* text;
		NautilusStatus status;
		std::function<void(Fixture&)> build;
	};
	const auto mismatch = NAUTILUS_ERROR_TYPE_MISMATCH;
	const auto invalid = NAUTILUS_ERROR_INVALID_ARGUMENT;
	const auto testCase = GENERATE_COPY(values<Case>({
	    {"different types: i64 and bool", mismatch,
	     [](Fixture& t) { nautilus_build_binary(t.f, NAUTILUS_OP_ADD, t.x, t.flag); }},
	    {"different types: i64 and u64", mismatch,
	     [](Fixture& t) {
		     nautilus_build_compare(t.f, NAUTILUS_CMP_LT, t.x, nautilus_build_int(t.f, NAUTILUS_TYPE_U64, 1));
	     }},
	    {"operands of type bool", mismatch,
	     [](Fixture& t) { nautilus_build_binary(t.f, NAUTILUS_OP_ADD, t.flag, t.flag); }},
	    {"operands of type f64", mismatch,
	     [](Fixture& t) {
		     const auto v = nautilus_build_float(t.f, NAUTILUS_TYPE_F64, 1);
		     nautilus_build_binary(t.f, NAUTILUS_OP_REM, v, v);
	     }},
	    {"operands of type ptr", mismatch,
	     [](Fixture& t) {
		     const auto v = nautilus_build_pointer(t.f, nullptr);
		     nautilus_build_binary(t.f, NAUTILUS_OP_SUB, v, v);
	     }},
	    {"EQ and NE only", mismatch, [](Fixture& t) { nautilus_build_compare(t.f, NAUTILUS_CMP_LT, t.flag, t.flag); }},
	    {"not a binary operation", invalid, [](Fixture& t) { nautilus_build_binary(t.f, 10, t.x, t.x); }},
	    {"not a binary operation", invalid, [](Fixture& t) { nautilus_build_binary(t.f, -1, t.x, t.x); }},
	    {"not a comparison", invalid, [](Fixture& t) { nautilus_build_compare(t.f, 6, t.x, t.x); }},
	    {"no parameter", invalid, [](Fixture& t) { nautilus_build_param(t.f, 2); }},
	    {"integer type", mismatch, [](Fixture& t) { nautilus_build_int(t.f, NAUTILUS_TYPE_BOOL, 1); }},
	    {"float type", mismatch, [](Fixture& t) { nautilus_build_float(t.f, NAUTILUS_TYPE_I32, 1); }},
	    {"not a type", invalid, [](Fixture& t) { nautilus_build_int(t.f, 99, 1); }},
	    {"must be a variable", invalid, [](Fixture& t) { nautilus_build_assign(t.f, t.x, t.x); }},
	    {"different types", mismatch,
	     [](Fixture& t) { nautilus_build_assign(t.f, nautilus_build_variable(t.f, t.x), t.flag); }},
	    {"negated", mismatch, [](Fixture& t) { nautilus_build_neg(t.f, t.flag); }},
	    {"complemented", mismatch,
	     [](Fixture& t) { nautilus_build_not(t.f, nautilus_build_float(t.f, NAUTILUS_TYPE_F32, 1)); }},
	    {"no conversion from bool to ptr", mismatch,
	     [](Fixture& t) { nautilus_build_cast(t.f, t.flag, NAUTILUS_TYPE_PTR); }},
	    {"no conversion from ptr to f64", mismatch,
	     [](Fixture& t) { nautilus_build_cast(t.f, nautilus_build_pointer(t.f, nullptr), NAUTILUS_TYPE_F64); }},
	    {"not the type of a value", invalid, [](Fixture& t) { nautilus_build_cast(t.f, t.x, NAUTILUS_TYPE_VOID); }},
	    {"condition must be a bool", mismatch, [](Fixture& t) { nautilus_build_select(t.f, t.x, t.x, t.x); }},
	    {"condition must be a bool", mismatch, [](Fixture& t) { nautilus_begin_if(t.f, t.x); }},
	    {"address must be a pointer", mismatch, [](Fixture& t) { nautilus_build_load(t.f, NAUTILUS_TYPE_I64, t.x); }},
	    {"address must be a pointer", mismatch, [](Fixture& t) { nautilus_build_store(t.f, t.x, t.x); }},
	    {"i64 or a u64", mismatch,
	     [](Fixture& t) {
		     nautilus_build_offset(t.f, nautilus_build_pointer(t.f, nullptr),
		                           nautilus_build_int(t.f, NAUTILUS_TYPE_I32, 1));
	     }},
	    {"power of two", invalid, [](Fixture& t) { nautilus_build_alloca(t.f, 8, 3); }},
	    {"power of two", invalid, [](Fixture& t) { nautilus_build_alloca(t.f, 8, 0); }},
	    {"power of two", invalid, [](Fixture& t) { nautilus_build_alloca(t.f, 8, 32); }},
	    {"must not be 0", invalid, [](Fixture& t) { nautilus_build_alloca(t.f, 0, 8); }},
	    {"number of arguments", invalid, [](Fixture& t) { nautilus_build_call(t.f, t.f, &t.x, 1); }},
	    {"argument 1 is a i64", mismatch,
	     [](Fixture& t) {
		     const NautilusValue args[] = {t.x, t.x};
		     nautilus_build_call(t.f, t.f, args, 2);
	     }},
	    {"callee is NULL", invalid, [](Fixture& t) { nautilus_build_call(t.f, nullptr, nullptr, 0); }},
	    {"target is NULL", invalid,
	     [](Fixture& t) { nautilus_build_call_native(t.f, nullptr, NAUTILUS_TYPE_VOID, nullptr, 0); }},
	    {"returns i64, not bool", mismatch, [](Fixture& t) { nautilus_build_return(t.f, t.flag); }},
	    {"returns a value", mismatch, [](Fixture& t) { nautilus_build_return_void(t.f); }},
	    {"bounds of a for must be integers", mismatch,
	     [](Fixture& t) { nautilus_begin_for(t.f, t.flag, t.flag, t.flag); }},
	    {"step of a for", mismatch, [](Fixture& t) { nautilus_begin_for(t.f, t.x, t.x, t.flag); }},
	    {"value is invalid", invalid, [](Fixture& t) { nautilus_build_neg(t.f, INVALID); }},
	}));
	Fixture t;
	testCase.build(t);
	t.requireError(testCase.status, testCase.text);
}

TEST_CASE("C API: a constant has the value and the width of its type", "[c-api]") {
	struct Constant {
		NautilusType type;
		int64_t value;
	};
	const std::vector<Constant> constants = {
	    {NAUTILUS_TYPE_I8, -128}, {NAUTILUS_TYPE_I16, -32768}, {NAUTILUS_TYPE_I32, INT32_MIN},  {NAUTILUS_TYPE_I64, -1},
	    {NAUTILUS_TYPE_U8, 255},  {NAUTILUS_TYPE_U16, 65535},  {NAUTILUS_TYPE_U32, 0xFFFFFFFF},
	};
	const Module module(nautilus_module_create());
	for (const auto& [type, value] : constants) {
		// widened, so that a constant with wrong upper bits is seen
		const auto f = addFunction(module, ("f" + std::to_string(type)).c_str(), NAUTILUS_TYPE_I64, {});
		nautilus_build_return(f, nautilus_build_cast(f, nautilus_build_int(f, type, value), NAUTILUS_TYPE_I64));
		INFO(lastError());
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	}
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
			INFO(lastError());
			REQUIRE(executable != nullptr);
			for (const auto& [type, value] : constants) {
				CAPTURE(type);
				NautilusScalar result {};
				REQUIRE(nautilus_executable_call(executable.get(), str(("f" + std::to_string(type)).c_str()), nullptr,
				                                 0, &result) == NAUTILUS_OK);
				CHECK(result.as.i64 == value);
			}
		}
	}
}

TEST_CASE("C API: the result of a void call is no operand", "[c-api]") {
	Fixture t;
	const auto g = addFunction(t.module, "g", NAUTILUS_TYPE_VOID, {}, NAUTILUS_LINKAGE_INTERNAL);
	REQUIRE(nautilus_function_finish(g) == NAUTILUS_OK);
	const auto nothing = nautilus_build_call(t.f, g, nullptr, 0);
	REQUIRE(nautilus_value_is_valid(nothing));
	CHECK(nautilus_value_type(t.f, nothing) == NAUTILUS_TYPE_VOID);
	SECTION("in an operation") {
		nautilus_build_binary(t.f, NAUTILUS_OP_ADD, nothing, nothing);
	}
	SECTION("in a cast") {
		nautilus_build_cast(t.f, nothing, NAUTILUS_TYPE_I64);
	}
	SECTION("in a variable") {
		nautilus_build_variable(t.f, nothing);
	}
	SECTION("in a return") {
		nautilus_build_return(t.f, nothing);
	}
	t.requireError(NAUTILUS_ERROR_TYPE_MISMATCH, "");
}

TEST_CASE("C API: values are used where they are visible", "[c-api]") {
	Fixture t;
	NautilusValue value = INVALID;
	const char* closed = "in a construct that is closed";
	SECTION("a value of an arm after the if") {
		nautilus_begin_if(t.f, t.flag);
		value = t.i64(1);
		nautilus_end_if(t.f);
	}
	SECTION("a value of an arm in the other arm") {
		nautilus_begin_if(t.f, t.flag);
		value = t.i64(1);
		nautilus_begin_else(t.f);
	}
	SECTION("a value of an arm in a later if at the same depth") {
		nautilus_begin_if(t.f, t.flag);
		value = t.i64(1);
		nautilus_end_if(t.f);
		nautilus_begin_if(t.f, t.flag);
	}
	SECTION("a value of a loop body in its step") {
		nautilus_begin_loop(t.f);
		nautilus_loop_while(t.f, t.flag);
		value = t.i64(1);
		nautilus_loop_step(t.f);
	}
	SECTION("a value of a loop condition after the loop") {
		nautilus_begin_loop(t.f);
		value = t.i64(1);
		nautilus_loop_while(t.f, t.flag);
		nautilus_end_loop(t.f);
	}
	SECTION("the index after the for") {
		value = nautilus_begin_for(t.f, t.x, t.x, t.i64(1));
		nautilus_end_for(t.f);
	}
	SECTION("a value of another function") {
		const auto g = addFunction(t.module, "g", NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_I64});
		value = nautilus_build_param(g, 0);
		closed = "belongs to another function";
	}
	SECTION("a value of a function of another module") {
		const Module other(nautilus_module_create());
		value = nautilus_build_param(addFunction(other, "f", NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_I64}), 0);
		closed = "belongs to another function";
	}
	REQUIRE(nautilus_value_is_valid(value));
	CHECK_FALSE(nautilus_value_is_valid(nautilus_build_neg(t.f, value)));
	t.requireError(NAUTILUS_ERROR_STALE_HANDLE, closed);
}

TEST_CASE("C API: constructs nest", "[c-api]") {
	struct Case {
		const char* text;
		std::function<void(Fixture&)> build;
	};
	const auto testCase = GENERATE(values<Case>({
	    {"not an if", [](Fixture& t) { nautilus_end_if(t.f); }},
	    {"not an if without an else", [](Fixture& t) { nautilus_begin_else(t.f); }},
	    {"not an if without an else",
	     [](Fixture& t) {
		     nautilus_begin_if(t.f, t.flag);
		     nautilus_begin_else(t.f);
		     nautilus_begin_else(t.f);
	     }},
	    {"not a loop in its body or step",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_end_loop(t.f); // no condition
	     }},
	    {"not a loop in its condition part", [](Fixture& t) { nautilus_loop_while(t.f, t.flag); }},
	    {"not a loop in its condition part",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_loop_while(t.f, t.flag);
		     nautilus_loop_while(t.f, t.flag);
	     }},
	    {"not a loop in its body",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_loop_while(t.f, t.flag);
		     nautilus_loop_step(t.f);
		     nautilus_loop_step(t.f);
	     }},
	    {"not a loop in its body",
	     [](Fixture& t) {
		     nautilus_begin_for(t.f, t.x, t.x, t.x);
		     nautilus_loop_step(t.f);
	     }},
	    {"not a loop in its body or step",
	     [](Fixture& t) {
		     nautilus_begin_for(t.f, t.x, t.x, t.x);
		     nautilus_end_loop(t.f);
	     }},
	    {"not a for",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_loop_while(t.f, t.flag);
		     nautilus_end_for(t.f);
	     }},
	    {"not a for",
	     [](Fixture& t) {
		     nautilus_begin_for(t.f, t.x, t.x, t.x);
		     nautilus_begin_if(t.f, t.flag);
		     nautilus_end_for(t.f);
	     }},
	    {"body of a loop only", [](Fixture& t) { nautilus_build_break(t.f); }},
	    {"body of a loop only",
	     [](Fixture& t) {
		     nautilus_begin_if(t.f, t.flag);
		     nautilus_build_continue(t.f);
	     }},
	    {"body of a loop only",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_begin_if(t.f, t.flag);
		     nautilus_build_break(t.f); // in the condition part
	     }},
	    {"body of a loop only",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_loop_while(t.f, t.flag);
		     nautilus_loop_step(t.f);
		     nautilus_build_continue(t.f);
	     }},
	    {"a construct is not closed",
	     [](Fixture& t) {
		     nautilus_begin_if(t.f, t.flag);
		     nautilus_build_return(t.f, t.x);
		     nautilus_function_finish(t.f);
	     }},
	    {"without returning a value", [](Fixture& t) { nautilus_function_finish(t.f); }},
	    {"without returning a value",
	     [](Fixture& t) {
		     nautilus_begin_loop(t.f);
		     nautilus_loop_while(t.f, t.flag);
		     nautilus_build_return(t.f, t.x);
		     nautilus_end_loop(t.f);
		     nautilus_function_finish(t.f);
	     }},
	}));
	Fixture t;
	testCase.build(t);
	t.requireError(NAUTILUS_ERROR_INVALID_STATE, testCase.text);
}

TEST_CASE("C API: NULL handles are rejected", "[c-api]") {
	CHECK_FALSE(nautilus_value_is_valid(nautilus_build_int(nullptr, NAUTILUS_TYPE_I64, 1)));
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_begin_loop(nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_function_finish(nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_module_print(nullptr, nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_options_set_bool(nullptr, str("debug"), true) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	nautilus_module_dispose(nullptr);
	nautilus_options_dispose(nullptr);
	nautilus_engine_dispose(nullptr);
	nautilus_executable_dispose(nullptr);
}

} // namespace nautilus::capi::test
