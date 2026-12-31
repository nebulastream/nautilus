#include "CApiTestUtil.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <atomic>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

/// What a module of the C API refers to outside of itself: data, bindings, names, native functions that fail,
/// intrinsics and functions of other modules.
namespace nautilus::capi::test {

namespace {

constexpr auto I64 = NAUTILUS_TYPE_I64;
constexpr auto PTR = NAUTILUS_TYPE_PTR;

int64_t triple(int64_t x) {
	return 3 * x;
}
int64_t raiseIfNegative(int64_t x) {
	if (x < 0) {
		nautilus_raise(str("negative"));
		nautilus_raise(str("the second error of a thread is dropped"));
	}
	return x + 1;
}
int64_t throwIfNegative(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("thrown by C++");
	}
	return x + 2;
}
int checksAfterRaise = 0;
void countCall() {
	++checksAfterRaise;
}

NautilusFunctionPointer fn(int64_t (*f)(int64_t)) {
	return reinterpret_cast<NautilusFunctionPointer>(f);
}
const auto throwIfNegativeThunk =
    reinterpret_cast<NautilusFunctionPointer>(&compiler::captureThrowingCall<int64_t, int64_t>);

/// The names of the native functions of this test.
struct Names {
	std::unordered_map<std::string, void*> addresses {{"triple", nautilus_function_address(fn(triple))},
	                                                  {"raise", nautilus_function_address(fn(raiseIfNegative))},
	                                                  {"throw", nautilus_function_address(fn(throwIfNegative))},
	                                                  {"throw.thunk", nautilus_function_address(throwIfNegativeThunk)}};
	static void* resolve(void* self, NautilusStringRef name) {
		const auto& all = static_cast<Names*>(self)->addresses;
		const auto it = all.find({name.data, name.length});
		return it != all.end() ? it->second : nullptr;
	}
};

int testRegistrations = [] {
	// a test intrinsic that throws, with the thunk that the registration instantiates
	ext::registerIntrinsicFor("captest.throw_if_negative", &throwIfNegative, 0, ext::Owner::Plugin);
	ext::ExtOpInfo op;
	op.name = "captest.op";
	op.version = 3;
	op.minCompatibleVersion = 2;
	op.shape.a = op.shape.b = ext::FieldKind::Value;
	op.sig.operands = 2;
	op.sig.resultFromOperand = 0;
	op.expand = [](ext::ExpandContext&) {
	};
	ext::ExtensionRegistry::instance().registerOp(op, ext::Owner::Plugin);
	return 0;
}();

NautilusStatus call(const Executable& executable, const char* name, int64_t argument, int64_t* result) {
	const auto scalar = nautilus_scalar_i64(argument);
	NautilusScalar out = nautilus_scalar_i64(0);
	const auto status = nautilus_executable_call(executable.get(), str(name), &scalar, 1, &out);
	*result = out.as.i64;
	return status;
}

int64_t callI64(const Executable& executable, const char* name, int64_t argument) {
	REQUIRE(executable != nullptr);
	int64_t result = 0;
	const auto status = call(executable, name, argument, &result);
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);
	return result;
}

Executable compile(const Engine& engine, const Module& module, NautilusOptionsRef overrides = nullptr) {
	Executable executable(nautilus_engine_compile(engine.get(), module.get(), overrides));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	return executable;
}

/// A module with one exported function `name`: i64 (i64 x), which returns what @p body returns.
template <typename Body>
Module oneFunction(const char* name, Body&& body) {
	Module module(nautilus_module_create());
	const auto f = addFunction(module, name, I64, {I64});
	nautilus_build_return(f, body(f, nautilus_build_param(f, 0)));
	INFO(lastError());
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	return module;
}

Engine engineFor(const char* backend) {
	return Engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
}

} // namespace

TEST_CASE("C API: data objects and runtime bindings", "[c-api]") {
	const int64_t table[] = {10, 20, 30};
	const auto module = oneFunction("f", [&](NautilusFunctionRef f, NautilusValue x) {
		const auto data = nautilus_build_data(f, table, sizeof(table), 16);
		const auto eight = nautilus_build_int(f, I64, 8);
		const auto entry = nautilus_build_offset(f, data, nautilus_build_binary(f, NAUTILUS_OP_MUL, x, eight));
		const auto factor = nautilus_build_binding(f, str("factor"), 8, 8);
		return nautilus_build_binary(f, NAUTILUS_OP_MUL, nautilus_build_load(f, I64, entry),
		                             nautilus_build_load(f, I64, factor));
	});
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto engine = engineFor(backend);
			CHECK(nautilus_engine_compile(engine.get(), module.get(), nullptr) == nullptr);
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			CHECK(lastError().find("factor") != std::string::npos);

			// each compile has memory of its own
			alignas(8) int64_t first = 2, second = 5;
			const Options one(nautilus_options_create()), two(nautilus_options_create());
			REQUIRE(nautilus_options_set_binding(one.get(), str("factor"), &first, 8, 8) == NAUTILUS_OK);
			REQUIRE(nautilus_options_set_binding(two.get(), str("factor"), &second, 8, 8) == NAUTILUS_OK);
			const auto a = compile(engine, module, one.get());
			const auto b = compile(engine, module, two.get());
			CHECK(callI64(a, "f", 1) == 40);
			CHECK(callI64(b, "f", 2) == 150);
			first = 7;
			CHECK(callI64(a, "f", 0) == 70);

			const Options wrong(nautilus_options_create());
			alignas(8) int64_t pair[2] = {};
			REQUIRE(nautilus_options_set_binding(wrong.get(), str("factor"), pair, 16, 8) == NAUTILUS_OK);
			CHECK(nautilus_engine_compile(engine.get(), module.get(), wrong.get()) == nullptr);
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
		}
	}
}

TEST_CASE("C API: native functions by name", "[c-api]") {
	Names names;
	const auto module = oneFunction("f", [](NautilusFunctionRef f, NautilusValue x) {
		const auto direct = nautilus_build_call_symbol(f, str("triple"), I64, &x, 1);
		return nautilus_build_call_indirect(f, nautilus_build_symbol(f, str("triple")), I64, &direct, 1);
	});
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto engine = engineFor(backend);
			CHECK(nautilus_engine_compile(engine.get(), module.get(), nullptr) == nullptr);
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			CHECK(lastError().find("triple") != std::string::npos);
			// too late for the engine, so the compile gets the resolver
			CHECK(nautilus_engine_set_resolver(engine.get(), &Names::resolve, &names) == NAUTILUS_ERROR_INVALID_STATE);
			const Options options(nautilus_options_create());
			REQUIRE(nautilus_options_set_resolver(options.get(), &Names::resolve, &names) == NAUTILUS_OK);
			CHECK(callI64(compile(engine, module, options.get()), "f", 5) == 45);

			const auto resolving = engineFor(backend);
			REQUIRE(nautilus_engine_set_resolver(resolving.get(), &Names::resolve, &names) == NAUTILUS_OK);
			CHECK(callI64(compile(resolving, module), "f", 2) == 18);
		}
	}
}

namespace {

/// A resolver that can be stopped while a compile calls it, and that counts how often it was released.
struct StoppableNames {
	std::atomic<bool> stop {false}, stopped {false}, goOn {false};
	std::atomic<int> released {0};
	static void* resolve(void* self, NautilusStringRef) {
		auto& names = *static_cast<StoppableNames*>(self);
		if (names.stop) {
			names.stopped = true;
			names.stopped.notify_all();
			names.goOn.wait(false);
		}
		return names.released == 0 ? nautilus_function_address(fn(triple)) : nullptr;
	}
	static void release(void* self) {
		++static_cast<StoppableNames*>(self)->released;
	}
};

} // namespace

TEST_CASE("C API: a resolver that is owned is released once", "[c-api]") {
	StoppableNames names;
	const auto set = [&](NautilusOptionsRef options, NautilusSymbolResolver resolver) {
		return nautilus_options_set_owned_resolver(options, resolver, &names, &StoppableNames::release);
	};
	Options options(nautilus_options_create());
	SECTION("when it is replaced, and with the options") {
		REQUIRE(set(options.get(), &StoppableNames::resolve) == NAUTILUS_OK);
		CHECK(names.released == 0);
		REQUIRE(set(options.get(), &StoppableNames::resolve) == NAUTILUS_OK);
		CHECK(names.released == 1);
		options.reset();
		CHECK(names.released == 2);
	}
	SECTION("when there is nothing to call or to set it on") {
		REQUIRE(set(options.get(), nullptr) == NAUTILUS_OK);
		CHECK(names.released == 1);
		CHECK(set(nullptr, &StoppableNames::resolve) == NAUTILUS_ERROR_INVALID_ARGUMENT);
		CHECK(names.released == 2);
	}
	SECTION("not without a function that does it") {
		CHECK(nautilus_options_set_owned_resolver(options.get(), &StoppableNames::resolve, &names, nullptr) ==
		      NAUTILUS_ERROR_INVALID_ARGUMENT);
	}
#if defined(ENABLE_TBC_BACKEND) && defined(ENABLE_C_BACKEND)
	SECTION("not before a compile in the background is over") {
		const auto module = oneFunction("f", [](NautilusFunctionRef f, NautilusValue x) {
			return nautilus_build_call_symbol(f, str("triple"), I64, &x, 1);
		});
		const auto tiers = withOption("engine.tier0.backend", "tbc");
		REQUIRE(nautilus_options_set_string(tiers.get(), str("engine.tier1.backend"), str("cpp")) == NAUTILUS_OK);
		REQUIRE(nautilus_options_set_string(tiers.get(), str("engine.tiered.promotion"), str("manual")) == NAUTILUS_OK);
		Engine engine(nautilus_engine_create(tiers.get()));
		REQUIRE(set(options.get(), &StoppableNames::resolve) == NAUTILUS_OK);
		auto executable = compile(engine, module, options.get());
		CHECK(callI64(executable, "f", 5) == 15);
		names.stop = true;
		REQUIRE(nautilus_executable_promote(executable.get()));
		names.stopped.wait(false);
		// the second tier is looking up a name: nobody but the library holds the resolver any more
		executable.reset();
		options.reset();
		CHECK(names.released == 0);
		names.goOn = true;
		names.goOn.notify_all();
		engine.reset(); // waits for the compile
		CHECK(names.released == 1);
	}
#endif
}

TEST_CASE("C API: native functions that fail", "[c-api]") {
	Names names;
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto options = withOption("engine.backend", backend);
			REQUIRE(nautilus_options_set_resolver(options.get(), &Names::resolve, &names) == NAUTILUS_OK);
			const Engine engine(nautilus_engine_create(options.get()));
			int64_t result = 0;

			SECTION("with an error that the code checks for") {
				const auto module = oneFunction("f", [](NautilusFunctionRef f, NautilusValue x) {
					const auto y = nautilus_build_call_native(f, fn(raiseIfNegative), I64, &x, 1);
					nautilus_build_check_raised(f);
					nautilus_build_call_native(f, countCall, NAUTILUS_TYPE_VOID, nullptr, 0);
					return y;
				});
				const auto executable = compile(engine, module);
				checksAfterRaise = 0;
				CHECK(callI64(executable, "f", 1) == 2);
				CHECK(call(executable, "f", -1, &result) == NAUTILUS_ERROR_EXCEPTION);
				CHECK(lastError().find("negative") != std::string::npos);
				CHECK(checksAfterRaise == 1); // the check left the function
				CHECK(callI64(executable, "f", 2) == 3);
				NautilusFunctionPointer pointer = nullptr;
				CHECK(nautilus_executable_function_pointer(executable.get(), str("f"), &pointer) ==
				      NAUTILUS_ERROR_MAY_THROW);
			}
			SECTION("with an error that the call reports") {
				const auto module = oneFunction("f", [](NautilusFunctionRef f, NautilusValue x) {
					return nautilus_build_call_native(f, fn(raiseIfNegative), I64, &x, 1);
				});
				const auto executable = compile(engine, module);
				CHECK(call(executable, "f", -1, &result) == NAUTILUS_ERROR_EXCEPTION);
				// an error that was raised before, by the native function that makes this call, stays its own
				nautilus_raise(str("outer"));
				CHECK(callI64(executable, "f", 1) == 2);
				CHECK(call(executable, "f", -1, &result) == NAUTILUS_ERROR_EXCEPTION);
				CHECK(lastError() == "negative");
				CHECK(compiler::takeRaisedError() == "outer");
			}
			SECTION("with a C++ exception") {
				const Module module(nautilus_module_create());
				const auto inner = addFunction(module, "inner", I64, {I64}, NAUTILUS_LINKAGE_INTERNAL);
				const auto x = nautilus_build_param(inner, 0);
				nautilus_build_return(inner, nautilus_build_call_native_throwing(inner, fn(throwIfNegative),
				                                                                 throwIfNegativeThunk, I64, &x, 1));
				REQUIRE(nautilus_function_finish(inner) == NAUTILUS_OK);
				const auto f = addFunction(module, "f", I64, {I64});
				const auto y = nautilus_build_param(f, 0);
				nautilus_build_return(f, nautilus_build_call(f, inner, &y, 1));
				REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
				const auto named = addFunction(module, "named", I64, {I64});
				const auto z = nautilus_build_param(named, 0);
				nautilus_build_return(
				    named, nautilus_build_call_symbol_throwing(named, str("throw"), str("throw.thunk"), I64, &z, 1));
				REQUIRE(nautilus_function_finish(named) == NAUTILUS_OK);
				const auto executable = compile(engine, module);
				for (const auto* name : {"f", "named"}) {
					CHECK(callI64(executable, name, 5) == 7);
					CHECK(call(executable, name, -5, &result) == NAUTILUS_ERROR_EXCEPTION);
					CHECK(lastError().find("thrown by C++") != std::string::npos);
				}
			}
			SECTION("as an intrinsic") {
				const auto module = oneFunction("f", [](NautilusFunctionRef f, NautilusValue x) {
					return nautilus_build_call_intrinsic(f, str("captest.throw_if_negative@1"), &x, 1);
				});
				const auto executable = compile(engine, module);
				CHECK(callI64(executable, "f", 5) == 7);
				CHECK(call(executable, "f", -5, &result) == NAUTILUS_ERROR_EXCEPTION);
				CHECK(lastError().find("thrown by C++") != std::string::npos);
			}
		}
	}
}

TEST_CASE("C API: intrinsics and extension operations", "[c-api]") {
	const Module module(nautilus_module_create());
	const auto f = addFunction(module, "copy", PTR, {PTR, PTR, NAUTILUS_TYPE_U64});
	const NautilusValue args[] = {nautilus_build_param(f, 0), nautilus_build_param(f, 1), nautilus_build_param(f, 2)};
	nautilus_build_return(f, nautilus_build_call_intrinsic(f, str("core.memcpy"), args, 3));
	INFO(lastError());
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto executable = compile(engineFor(backend), module);
			const char from[] = "twelve bytes";
			char to[sizeof(from)] = {};
			const NautilusScalar scalars[] = {nautilus_scalar_ptr(to), nautilus_scalar_ptr(const_cast<char*>(from)),
			                                  u64(sizeof(from))};
			CHECK(nautilus_executable_call(executable.get(), str("copy"), scalars, 3, nullptr) == NAUTILUS_OK);
			CHECK(std::strcmp(from, to) == 0);
		}
	}

	const auto error = [](auto&& build) {
		const Module m(nautilus_module_create());
		const auto g = addFunction(m, "g", I64, {I64});
		build(g, nautilus_build_param(g, 0));
		return nautilus_last_error_code();
	};
	CHECK(error([](auto g, auto x) { nautilus_build_call_intrinsic(g, str("core.nothing"), &x, 1); }) ==
	      NAUTILUS_ERROR_NOT_FOUND);
	CHECK(error([](auto g, auto x) { nautilus_build_call_intrinsic(g, str("core.memcpy@9"), &x, 1); }) ==
	      NAUTILUS_ERROR_NOT_FOUND);
	CHECK(error([](auto g, auto x) { nautilus_build_call_intrinsic(g, str("core.memcpy"), &x, 1); }) ==
	      NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([](auto g, auto x) {
		      const NautilusValue values[] = {x, x, x};
		      nautilus_build_call_intrinsic(g, str("core.memcpy"), values, 3);
	      }) == NAUTILUS_ERROR_TYPE_MISMATCH);

	const auto extended = oneFunction("g", [](NautilusFunctionRef g, NautilusValue x) {
		const NautilusValue values[] = {x, x};
		return nautilus_build_extension(g, str("captest.op@2"), I64, values, 2);
	});
	NautilusString text;
	REQUIRE(nautilus_module_print(extended.get(), &text) == NAUTILUS_OK);
	CHECK(std::string(text.data, text.length).find("captest.op") != std::string::npos);
	nautilus_string_dispose(text);
	CHECK(error([](auto g, auto x) { nautilus_build_extension(g, str("captest.op@1"), I64, &x, 1); }) ==
	      NAUTILUS_ERROR_NOT_FOUND);
	CHECK(error([](auto g, auto x) { nautilus_build_extension(g, str("captest.op"), I64, &x, 1); }) ==
	      NAUTILUS_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("C API: a function has an address", "[c-api]") {
	const Module module(nautilus_module_create());
	const auto caller = addFunction(module, "f", I64, {I64});
	const NautilusType parameter = I64;
	const auto twice =
	    nautilus_module_add_function(module.get(), str("twice"), I64, &parameter, 1, NAUTILUS_LINKAGE_INTERNAL);
	const auto x = nautilus_build_param(caller, 0);
	// its address is taken before it is built
	const auto address = nautilus_build_function_address(caller, twice);
	CHECK(nautilus_value_type(caller, address) == NAUTILUS_TYPE_PTR);
	nautilus_build_return(caller, nautilus_build_call_indirect(caller, address, I64, &x, 1));
	REQUIRE(nautilus_function_finish(caller) == NAUTILUS_OK);
	const auto y = nautilus_build_param(twice, 0);
	nautilus_build_return(twice, nautilus_build_binary(twice, NAUTILUS_OP_ADD, y, y));
	REQUIRE(nautilus_function_finish(twice) == NAUTILUS_OK);

	const Module other(nautilus_module_create());
	const auto g = addFunction(other, "g", NAUTILUS_TYPE_PTR, {});
	CHECK_FALSE(nautilus_value_is_valid(nautilus_build_function_address(g, twice)));
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto engine = engineFor(backend);
			CHECK(callI64(compile(engine, module), "f", 21) == 42);
		}
	}
}

TEST_CASE("C API: guarantees of native functions and probabilities", "[c-api]") {
	static int calls = 0;
	const auto square = +[](int64_t x) -> int64_t {
		++calls;
		return x * x;
	};
	const auto target = reinterpret_cast<NautilusFunctionPointer>(square);
	const auto module = oneFunction("f", [&](NautilusFunctionRef f, NautilusValue x) {
		const auto sum = nautilus_build_variable(f, nautilus_build_int(f, I64, 0));
		const auto i = nautilus_build_variable(f, x);
		const auto zero = nautilus_build_int(f, I64, 0);
		// not used, so a pure call need not be made
		nautilus_build_call_native_guaranteed(f, target, NAUTILUS_GUARANTEE_PURE, I64, &x, 1);
		nautilus_begin_loop(f);
		nautilus_loop_while_probability(f, nautilus_build_compare(f, NAUTILUS_CMP_GT, i, zero), 0.9);
		nautilus_begin_if_probability(f, nautilus_build_compare(f, NAUTILUS_CMP_GT, i, x), 0.0);
		nautilus_build_break(f);
		nautilus_end_if(f);
		nautilus_build_assign(f, sum, nautilus_build_binary(f, NAUTILUS_OP_ADD, sum, i));
		nautilus_loop_step(f);
		nautilus_build_assign(f, i, nautilus_build_binary(f, NAUTILUS_OP_SUB, i, nautilus_build_int(f, I64, 1)));
		nautilus_end_loop(f);
		return sum;
	});
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			calls = 0;
			CHECK(callI64(compile(engineFor(backend), module), "f", 10) == 55);
			CHECK(calls <= 1);
		}
	}
	const auto rejects = [&](auto&& body) {
		const Module rejected(nautilus_module_create());
		const auto f = addFunction(rejected, "f", I64, {I64});
		body(f);
		return nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT &&
		       nautilus_function_finish(f) == NAUTILUS_ERROR_INVALID_ARGUMENT;
	};
	CHECK(rejects([](NautilusFunctionRef f) { nautilus_begin_if_probability(f, nautilus_build_bool(f, true), 1.5); }));
	CHECK(rejects(
	    [](NautilusFunctionRef f) { nautilus_begin_if_probability(f, nautilus_build_bool(f, true), std::nan("")); }));
	CHECK(rejects([&](NautilusFunctionRef f) {
		nautilus_build_call_native_guaranteed(f, target, NAUTILUS_GUARANTEE_PURE | NAUTILUS_GUARANTEE_READ_ONLY, I64,
		                                      nullptr, 0);
	}));
	CHECK(rejects(
	    [&](NautilusFunctionRef f) { nautilus_build_call_native_guaranteed(f, target, 1u << 9, I64, nullptr, 0); }));
	CHECK(nautilus_has_intrinsic(str("core.memcpy")));
	CHECK_FALSE(nautilus_has_intrinsic(str("core.missing")));
}

TEST_CASE("C API: what is said about a loop", "[c-api]") {
	const auto module = oneFunction("f", [&](NautilusFunctionRef f, NautilusValue x) {
		const auto sum = nautilus_build_variable(f, nautilus_build_int(f, I64, 0));
		const auto one = nautilus_build_int(f, I64, 1);
		// in the condition part, in a construct of the body, and of the two calls the last one counts
		const auto i = nautilus_begin_for(f, nautilus_build_int(f, I64, 0), x, one);
		CHECK(nautilus_set_loop_attributes(f, NAUTILUS_LOOP_NO_VECTORIZE) == NAUTILUS_OK);
		nautilus_begin_loop(f);
		CHECK(nautilus_set_loop_attributes(f, NAUTILUS_LOOP_UNROLL(3)) == NAUTILUS_OK);
		nautilus_loop_while(f, nautilus_build_compare(f, NAUTILUS_CMP_LT, sum, i));
		nautilus_begin_if(f, nautilus_build_compare(f, NAUTILUS_CMP_GT, sum, x));
		CHECK(nautilus_set_loop_attributes(f, NAUTILUS_LOOP_NO_OVERLAP | NAUTILUS_LOOP_UNROLL(3)) == NAUTILUS_OK);
		nautilus_build_break(f);
		nautilus_end_if(f);
		nautilus_build_assign(f, sum, nautilus_build_binary(f, NAUTILUS_OP_ADD, sum, one));
		nautilus_end_loop(f);
		CHECK(nautilus_set_loop_attributes(f, NAUTILUS_LOOP_VECTORIZE) == NAUTILUS_OK);
		nautilus_end_for(f);
		return sum;
	});
	NautilusString text;
	REQUIRE(nautilus_module_print(module.get(), &text) == NAUTILUS_OK);
	const std::string printed(text.data, text.length);
	nautilus_string_dispose(text);
	INFO(printed);
	const auto outer = printed.find(" loop(vectorize):");
	const auto inner = printed.find(" loop(nooverlap, unroll 3):");
	CHECK(outer != std::string::npos);
	CHECK(inner != std::string::npos);
	CHECK(outer < inner);
	CHECK(printed.find(" loop(", inner + 1) == std::string::npos);
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			CHECK(callI64(compile(engineFor(backend), module), "f", 10) == 9);
		}
	}
	const auto rejects = [&](NautilusStatus status, auto&& body) {
		const Module rejected(nautilus_module_create());
		const auto f = addFunction(rejected, "f", I64, {I64});
		body(f);
		return nautilus_last_error_code() == status && nautilus_function_finish(f) == status;
	};
	// no loop is open: not before one, not in an `if`, not after one
	CHECK(rejects(NAUTILUS_ERROR_INVALID_STATE,
	              [](NautilusFunctionRef f) { nautilus_set_loop_attributes(f, NAUTILUS_LOOP_NO_OVERLAP); }));
	CHECK(rejects(NAUTILUS_ERROR_INVALID_STATE, [](NautilusFunctionRef f) {
		nautilus_begin_if(f, nautilus_build_bool(f, true));
		nautilus_set_loop_attributes(f, NAUTILUS_LOOP_NO_OVERLAP);
	}));
	CHECK(rejects(NAUTILUS_ERROR_INVALID_STATE, [](NautilusFunctionRef f) {
		nautilus_begin_loop(f);
		nautilus_loop_while(f, nautilus_build_bool(f, false));
		nautilus_end_loop(f);
		nautilus_set_loop_attributes(f, NAUTILUS_LOOP_NO_OVERLAP);
	}));
	const auto inLoop = [](NautilusLoopAttributes attributes) {
		return [attributes](NautilusFunctionRef f) {
			nautilus_begin_loop(f);
			nautilus_set_loop_attributes(f, attributes);
		};
	};
	CHECK(rejects(NAUTILUS_ERROR_INVALID_ARGUMENT, inLoop(NAUTILUS_LOOP_VECTORIZE | NAUTILUS_LOOP_NO_VECTORIZE)));
	CHECK(rejects(NAUTILUS_ERROR_INVALID_ARGUMENT, inLoop(1u << 3)));
	CHECK(rejects(NAUTILUS_ERROR_INVALID_ARGUMENT, inLoop(1u << 15)));
}

TEST_CASE("C API: functions of other modules", "[c-api]") {
	const Module library(nautilus_module_create());
	REQUIRE(nautilus_module_set_name(library.get(), str("library")) == NAUTILUS_OK);
	{
		const auto plus = addFunction(library, "plus", I64, {I64, NAUTILUS_TYPE_I32});
		nautilus_build_return(plus,
		                      nautilus_build_binary(plus, NAUTILUS_OP_ADD, nautilus_build_param(plus, 0),
		                                            nautilus_build_cast(plus, nautilus_build_param(plus, 1), I64)));
		REQUIRE(nautilus_function_finish(plus) == NAUTILUS_OK);
		const auto divide = addFunction(library, "divide", I64, {I64, I64});
		nautilus_build_return(divide, nautilus_build_binary(divide, NAUTILUS_OP_DIV, nautilus_build_param(divide, 0),
		                                                    nautilus_build_param(divide, 1)));
		REQUIRE(nautilus_function_finish(divide) == NAUTILUS_OK);
	}
	const auto imports = [](const char* name, NautilusImportKind kind, NautilusType second) {
		return oneFunction("f", [&](NautilusFunctionRef f, NautilusValue x) {
			const NautilusValue args[] = {nautilus_build_int(f, I64, 100), nautilus_build_cast(f, x, second)};
			const auto once = nautilus_build_call_imported(f, str("library"), str(name), kind, I64, args, 2);
			const NautilusValue again[] = {once, args[1]};
			return nautilus_build_call_imported(f, str("library"), str(name), kind, I64, again, 2);
		});
	};
	const auto plus = imports("plus", NAUTILUS_IMPORT_NO_THROW, NAUTILUS_TYPE_I32);
	const auto divide = imports("divide", NAUTILUS_IMPORT_MAY_THROW, I64);
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const auto engine = engineFor(backend);
			CHECK(nautilus_engine_compile(engine.get(), plus.get(), nullptr) == nullptr);
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			auto exporter = compile(engine, library);
			CHECK(nautilus_engine_compile(engine.get(), library.get(), nullptr) == nullptr); // the name is taken
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);

			const auto adds = compile(engine, plus);
			const auto divides = compile(engine, divide);
			exporter.reset(); // the importers keep it alive
			CHECK(callI64(adds, "f", -7) == 86);
			CHECK(callI64(divides, "f", 5) == 4);
			int64_t result = 0;
			CHECK(call(divides, "f", 0, &result) == NAUTILUS_ERROR_EXCEPTION);
			CHECK(callI64(divides, "f", -1) == 100);

			for (const auto& [name, kind, second] : {std::tuple {"plus", NAUTILUS_IMPORT_NO_THROW, I64},
			                                         {"plus", NAUTILUS_IMPORT_MAY_THROW, I64},
			                                         {"divide", NAUTILUS_IMPORT_NO_THROW, I64},
			                                         {"absent", NAUTILUS_IMPORT_MAY_THROW, I64}}) {
				const auto wrong = imports(name, kind, second);
				CHECK(nautilus_engine_compile(engine.get(), wrong.get(), nullptr) == nullptr);
				CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
				INFO(lastError());
				CHECK(lastError().find("$call") == std::string::npos);
			}
		}
	}
}

TEST_CASE("C API: what the module refers to is checked while it is built", "[c-api]") {
	const auto error = [](auto&& build) {
		const Module m(nautilus_module_create());
		const auto f = addFunction(m, "f", I64, {I64});
		build(f, nautilus_build_param(f, 0));
		return nautilus_last_error_code();
	};
	const int64_t value = 0;
	const NautilusStringRef empty {"", 0};
	CHECK(error([&](auto f, auto) { nautilus_build_data(f, nullptr, 8, 8); }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto) { nautilus_build_data(f, &value, 0, 8); }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto) { nautilus_build_data(f, &value, 8, 3); }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto) { nautilus_build_binding(f, empty, 8, 8); }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto) {
		      nautilus_build_binding(f, str("b"), 8, 8);
		      nautilus_build_binding(f, str("b"), 16, 8);
	      }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto) { nautilus_build_symbol(f, empty); }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto x) {
		      nautilus_build_call_native_throwing(f, fn(throwIfNegative), nullptr, I64, &x, 1);
	      }) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(error([&](auto f, auto x) {
		      nautilus_build_call_imported(f, str("m"), str("g"), NAUTILUS_IMPORT_NO_THROW, I64, &x, 1);
		      nautilus_build_call_imported(f, str("m"), str("g"), NAUTILUS_IMPORT_NO_THROW, I64, &x, 0);
	      }) == NAUTILUS_ERROR_TYPE_MISMATCH);
	CHECK(error([&](auto f, auto x) { nautilus_build_call_imported(f, str("m"), str("g"), 7, I64, &x, 1); }) ==
	      NAUTILUS_ERROR_INVALID_ARGUMENT);

	const Module module(nautilus_module_create());
	CHECK(nautilus_module_set_name(module.get(), empty) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_module_set_name(nullptr, str("m")) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	const Options options(nautilus_options_create());
	alignas(8) int64_t memory = 0;
	CHECK(nautilus_options_set_binding(options.get(), str("b"), &memory, 8, 3) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_options_set_binding(options.get(), str("b"), nullptr, 8, 8) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_options_set_binding(options.get(), str("b"), &memory, 8, 8) == NAUTILUS_OK);
	CHECK(nautilus_options_set_binding(nullptr, str("b"), &memory, 8, 8) == NAUTILUS_ERROR_INVALID_ARGUMENT);
}

} // namespace nautilus::capi::test
