// A program as a user writes it to compile functions at build time: traces the kernels and writes an object and a
// header for each module.
#include "HostFunctions.h"
#include "InlineFunctions.hpp"
#include <array>
#include <cstdio>
#include <exception>
#include <nautilus/Engine.hpp>
#include <nautilus/RuntimeBinding.hpp>
#include <nautilus/aot/Emit.hpp>
#include <nautilus/data.hpp>
#include <nautilus/function.hpp>
#include <nautilus/nautilus_function.hpp>
#include <nautilus/val_func.hpp>

using namespace nautilus;

int64_t onlyInGenerator(int64_t value) {
	return 2 * value;
}

int64_t tracerAtStart() {
	return aot::linkSymbolNamer() ? 1 : 0;
}

template int64_t usesTracer<int>;

namespace {

val<int64_t> sum(val<int64_t*> values, val<int64_t> count) {
	val<int64_t> total = 0;
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		total = total + values[i];
	}
	return total;
}

val<int32_t> divide(val<int32_t> a, val<int32_t> b) {
	return a / b;
}

val<int64_t> addTwice(val<int64_t> a, val<int64_t> b) {
	return invoke(aot_test_add, invoke(aot_test_add, a, b), b);
}

val<int64_t> checked(val<int64_t> value) {
	return invoke(aot_test_checked, value) + 1;
}

val<int32_t> twiceKernel(val<int32_t> value) {
	return invoke(twice, value) + 1;
}

/// The function that `addTwice` calls as well, here as a value.
val<int64_t> apply(val<int64_t> a) {
	val<int64_t (*)(int64_t, int64_t)> add = &aot_test_add;
	return add(a, a);
}

val<int64_t> hostCalls() {
	return *val<int64_t*>(&aot_test_calls);
}

val<uint8_t> prime(val<uint32_t> index) {
	const auto table = constData(std::array<uint8_t, 8> {2, 3, 5, 7, 11, 13, 17, 19});
	return table[index & val<uint32_t>(7)];
}

val<bool> narrow(val<int8_t> a, val<uint8_t> b, val<int16_t> c, val<uint16_t> d) {
	return val<int32_t>(a) + val<int32_t>(b) == val<int32_t>(c) + val<int32_t>(d);
}

val<double> quotient(val<double> a, val<float> b) {
	return a / val<double>(b);
}

/// The state that the kernels of the modules `stateful` and `single` have; the objects of the generator only stand for
/// those of the program.
struct State {
	int64_t total = 0;
	int32_t calls = 0;
};

engine::CompiledModule compileStateful(engine::NautilusModule module, State& state) {
	RuntimeBindings bindings;
	const auto total = bindings.bind<int64_t>("operator/total", &state.total);
	const auto calls = bindings.bind<int32_t>("calls", &state.calls);
	module.setRuntimeBindings(bindings);
	NautilusFunction count {"count", [calls](val<int32_t> by) { *calls.get() += by; }};
	module.registerFunction<val<int64_t>(val<int64_t*>, val<int64_t>)>(
	    "accumulate", [total, &count](val<int64_t*> values, val<int64_t> size) {
		    for (val<int64_t> i = 0; i < size; i = i + 1) {
			    *total.get() += values[i];
			    count(val<int32_t>(1));
		    }
		    return *total.get();
	    });
	module.registerFunction<val<int64_t>(val<int64_t>)>("negate", [](val<int64_t> value) { return -value; });
	return module.compile();
}

engine::CompiledModule compileInlines(engine::NautilusModule module) {
	module.registerFunction("triple", +[](val<int64_t> x) { return invoke(tripled<int64_t>, x); });
	module.registerFunction<val<int64_t>()>("ticket", [] { return invoke(nextTicket); });
	module.registerFunction("checked", +[](val<int64_t> x) { return invoke(notNegative, x); });
	return module.compile();
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 4 && argc != 5) {
		std::fprintf(stderr, "usage: %s <kernels> <stateful> <single> [<inlines>]\n", argv[0]);
		return 1;
	}
	try {
		engine::NautilusEngine engine;
		engine.setSymbolNamer(aot::linkSymbolNamer());
		engine.setSymbolResolver(dlSymbolResolver());
		auto module = engine.createModule("kernels");
		module.registerFunction("sum", sum);
		module.registerFunction("divide", divide);
		module.registerFunction("add_twice", addTwice);
		module.registerFunction("checked", checked);
		module.registerFunction("twice", twiceKernel);
		module.registerFunction("apply", apply);
		module.registerFunction("host_calls", hostCalls);
		module.registerFunction("prime", prime);
		module.registerFunction("narrow", narrow);
		module.registerFunction("quotient", quotient);
		aot::emit(module.compile()).writeTo(argv[1]);

		State state;
		aot::emit(compileStateful(engine.createModule("stateful"), state)).writeTo(argv[2]);
		aot::EmitOptions options;
		options.bindings = aot::EmitOptions::Bindings::Symbols;
		aot::emit(compileStateful(engine.createModule("single"), state), options).writeTo(argv[3]);
		if (argc == 5) {
			aot::emit(compileInlines(engine.createModule("inlines"))).writeTo(argv[4]);
		}
	} catch (const std::exception& e) {
		std::fprintf(stderr, "%s\n", e.what());
		return 1;
	}
	return 0;
}
