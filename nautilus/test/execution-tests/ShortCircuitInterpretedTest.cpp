// `&&` and `||` with `tracing.shortCircuit` in a function that is interpreted: C++ evaluates the right operand, with a
// tracer that ignores its operations if the left one decides (tracing::OperandSkip). That the results are those of the
// compiled code is in program-tests/ShortCircuitTest.cpp; here is what only the interpreter does.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <stdexcept>

#ifdef ENABLE_TRACING

namespace nautilus::engine {

namespace {

NautilusEngine interpreter(bool shortCircuit = true) {
	return testing::makeEngine("interpreter",
	                           [&](Options& options) { options.setOption("tracing.shortCircuit", shortCircuit); });
}

int calls = 0, constructed = 0, destructed = 0;

int64_t count(int64_t value) {
	++calls;
	return value;
}

struct Counted {
	int64_t value;
	explicit Counted(int64_t* p) : value(*p) {
		++constructed;
	}
	Counted(const Counted& other) : value(other.value) {
		++constructed;
	}
	~Counted() {
		++destructed;
	}
};

int64_t valueOf(Counted* object) {
	return object->value;
}

val<int64_t> callInOperand(val<int64_t> x) {
	return select(x > 0 && invoke(count, x) > 5, val<int64_t>(1), val<int64_t>(0));
}

/// The temporary is destroyed at the end of the full expression, when nothing is skipped any more.
val<bool> temporaryObject(val<int64_t*> p) {
	return p != nullptr && invoke(valueOf, &val<Counted>(p)) > 3;
}

val<int64_t> consume(val<Counted> object) {
	return invoke(valueOf, &object);
}

/// An object that is moved into the operand stays where it is if nothing runs there.
val<int64_t> movedObject(val<bool> first, val<int64_t*> p) {
	val<Counted> object {p};
	val<bool> large = first && consume(std::move(object)) > 3;
	return select(large, val<int64_t>(1), val<int64_t>(0));
}

val<int64_t> keptObject(val<bool> first, val<int64_t*> p) {
	val<Counted> object {p};
	val<int64_t> r = 0;
	if (first && consume(std::move(object)) > 3) {
		return 1;
	}
	// where the operand is skipped nothing was moved, which is what is tested
	r = invoke(valueOf, &object); // NOLINT(bugprone-use-after-move)
	return r;
}

val<bool> loopsUntilBreak(val<int64_t> x) {
	while (true) {
		if (x > 100) {
			break;
		}
		x = x + 1;
	}
	for (val<int64_t> i = 0; i < x; i = i + 1) {
		x = x - 1;
	}
	return x > 0;
}

val<bool> constructs(val<int64_t> n, val<int64_t*> out) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t>& i) {
		If(i == 3, [&] { Break(); });
		out[i] = i;
		sum = sum + i;
	});
	region([&] { sum = sum + 1; });
	for (static_val<int> i = 0; i < 3; ++i) {
		*out = sum;
	}
	return sum > 0;
}

val<int64_t> manyOperands(val<int64_t> x, val<int64_t*> out) {
	val<int64_t> r = 0;
	if (x > 0 && loopsUntilBreak(x)) {
		r = r + 1;
	}
	if (x > 0 && constructs(x, out)) {
		r = r + 2;
	}
	// the inner operators are in an operand that is skipped, or skip on their own
	if (x > 0 && (x > 5 && invoke(count, x) > 0)) {
		r = r + 4;
	}
	if ((x > 0 && invoke(count, x) > 0) || (x == 0 && invoke(count, x) == 0)) {
		r = r + 8;
	}
	return r;
}

val<bool> throwsNatively() {
	throw std::out_of_range("in the operand");
}

val<int64_t> throwingOperand(val<int64_t> x) {
	val<bool> r = x > 0 && throwsNatively();
	return select(r, val<int64_t>(1), val<int64_t>(0));
}

val<int64_t> endlessOperand(val<int64_t> x) {
	const auto endless = [&]() -> val<bool> {
		while (true) {
			If(x > 0, [&] { Return(x); });
		}
	};
	val<bool> r = x > 0 && endless();
	return select(r, val<int64_t>(1), val<int64_t>(0));
}

val<int64_t> exitInOperand(val<int64_t> x) {
	const auto exit = []() -> val<bool> {
		Return(val<int64_t>(5));
	};
	val<bool> r = x > 0 && exit();
	return select(r, val<int64_t>(1), val<int64_t>(0));
}

NautilusEngine* innerEngine = nullptr;
int64_t interpretElsewhere(int64_t x) {
	return innerEngine->registerFunction(callInOperand)(x);
}
val<int64_t> nestedInterpreter(val<int64_t> x) {
	val<int64_t> r = invoke(interpretElsewhere, x);
	return r + select(x > 0 && invoke(count, x) > 5, val<int64_t>(1), val<int64_t>(0));
}

} // namespace

TEST_CASE("Interpreted && and || skip the right operand with tracing.shortCircuit") {
	for (const bool shortCircuit : {false, true}) {
		auto engine = interpreter(shortCircuit);
		auto f = engine.registerFunction(callInOperand);
		calls = 0;
		CHECK(f(0) == 0);
		CHECK(calls == (shortCircuit ? 0 : 1));
		CHECK(f(6) == 1);
		CHECK(calls == (shortCircuit ? 1 : 2));
	}
	SECTION("it is an option of the module") {
		auto engine = interpreter(false);
		auto module = engine.createModule();
		module.setOption("tracing.shortCircuit", true);
		module.registerFunction<val<int64_t>(val<int64_t>)>("f", callInOperand);
		auto compiled = module.compile();
		auto f = compiled.getFunction<int64_t(int64_t)>("f");
		calls = 0;
		CHECK(f(0) == 0);
		CHECK(calls == 0);
	}
	SECTION("a function of another module in between has its own") {
		auto outer = interpreter(true);
		auto inner = interpreter(false);
		innerEngine = &inner;
		auto f = outer.registerFunction(nestedInterpreter);
		calls = 0;
		CHECK(f(0) == 0);
		CHECK(calls == 1); // of the inner function
	}
}

TEST_CASE("Objects in a skipped operand of an interpreted function") {
	auto engine = interpreter();
	int64_t large = 9, small = 1;
	constructed = destructed = 0;
	SECTION("a temporary") {
		auto f = engine.registerFunction(temporaryObject);
		CHECK(f(&large));
		CHECK_FALSE(f(&small));
		CHECK(constructed == 2);
		CHECK(destructed == 2);
		CHECK_FALSE(f(nullptr));
		CHECK(constructed == 2);
		CHECK(destructed == 2);
	}
	SECTION("one that is moved into it") {
		auto f = engine.registerFunction(movedObject);
		CHECK(f(true, &large) == 1);
		CHECK(f(false, &large) == 0);
		CHECK(constructed == destructed);
		auto kept = engine.registerFunction(keptObject);
		CHECK(kept(false, &large) == 9);
		CHECK(kept(true, &large) == 1);
		CHECK(constructed == destructed);
	}
}

TEST_CASE("Control flow in a skipped operand of an interpreted function") {
	auto engine = interpreter();
	auto f = engine.registerFunction(manyOperands);
	int64_t out[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
	calls = 0;
	CHECK(f(-1, out) == 0);
	CHECK(calls == 0);
	CHECK(out[0] == -1);
	CHECK(f(0, out) == 8);
	CHECK(calls == 1);
	CHECK(out[0] == -1);
	CHECK(f(2, out) == 1 + 2 + 8);
	CHECK(calls == 2);
	CHECK(out[0] == 2);
	CHECK(out[1] == 1);
	CHECK(f(6, out) == 1 + 2 + 4 + 8);
	CHECK(calls == 4);
}

TEST_CASE("Errors in a skipped operand of an interpreted function") {
	auto engine = interpreter();
	auto counted = engine.registerFunction(callInOperand);
	SECTION("a native exception leaves nothing behind") {
		auto f = engine.registerFunction(throwingOperand);
		CHECK_THROWS_AS(f(1), std::out_of_range);
		CHECK_THROWS_AS(f(0), std::out_of_range); // native code runs in either case
	}
	SECTION("a native loop that only an exit in an arm ends") {
		auto f = engine.registerFunction(endlessOperand);
		CHECK(f(3) == 3);
		CHECK_THROWS_AS(f(0), RuntimeException);
	}
	SECTION("an exit") {
		auto f = engine.registerFunction(exitInOperand);
		CHECK(f(3) == 5);
		CHECK_THROWS_AS(f(0), RuntimeException);
	}
	// values are computed again, and operands skipped
	calls = 0;
	CHECK(counted(6) == 1);
	CHECK(counted(0) == 0);
	CHECK(calls == 1);
}

} // namespace nautilus::engine

#endif
