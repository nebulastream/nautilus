// Compiles functions that use the plugin ahead of time: twice, with the code that the backend has for them, and with
// calls of all their functions.
#include "Containers.hpp"
#include <cstdio>
#include <exception>
#include <nautilus/Engine.hpp>
#include <nautilus/aot/Emit.hpp>
#include <nautilus/data.hpp>
#include <nautilus/std/atomic.h>
#include <nautilus/std/bit.h>
#include <nautilus/std/cmath.h>
#include <nautilus/std/cstdlib.h>
#include <nautilus/std/cstring.h>
#include <nautilus/std/plugin.hpp>
#include <nautilus/std/string.h>
#include <nautilus/std/vector.h>
#include <string>

using namespace nautilus;

namespace {

void emitModule(bool intrinsics, const std::string& name, const char* stem) {
	engine::Options options;
	options.setOption("mlir.enableIntrinsics", intrinsics);
	engine::NautilusEngine engine(options);
	engine.setSymbolNamer(aot::linkSymbolNamer());
	engine.setSymbolResolver(dlSymbolResolver());
	auto module = engine.createModule(name);
#define FUNCTION1(NAME, T) module.registerFunction(#NAME "_" #T, +[](val<T> x) { return nautilus::NAME(x); });
#define FUNCTION2(NAME, T)                                                                                             \
	module.registerFunction(#NAME "_" #T, +[](val<T> x, val<T> y) { return nautilus::NAME(x, y); });
#include "Functions.inc.hpp"
#undef FUNCTION1
#undef FUNCTION2
	module.registerFunction(
	    "sin", +[](val<float> x, val<double> y) { return val<double>(nautilus::sin(x)) + nautilus::sin(y); });
	module.registerFunction(
	    "add", +[](val<int64_t*> at, val<int64_t> by) { return atomic_ref_fetch_add_seqcst(at, by); });
	module.registerFunction(
	    "exchange", +[](val<int32_t*> at, val<int32_t*> expected, val<int32_t> to) {
		    return atomic_ref_compare_exchange_strong(at, expected, to);
	    });
	module.registerFunction(
	    "parse", +[](val<const char*> text) {
		    const auto copy = nautilus::malloc(nautilus::strlen(text) + 1);
		    nautilus::strcpy(static_cast<val<char*>>(copy), text);
		    const auto value =
		        nautilus::strtol(static_cast<val<const char*>>(copy), val<const char**>(nullptr), val<int>(10));
		    nautilus::free(copy);
		    return value;
	    });
	aot::emit(module.compile()).writeTo(stem);
}

// A `val` of a container that is made from a pointer owns the object until it is released.

void evens(val<std::vector<int64_t>*> out, val<int64_t> count) {
	val<std::vector<int64_t>> values(out);
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		if (i % 2 == 0) {
			values.push_back(i);
		}
	}
	values.release();
}

void copyRows(val<std::vector<Row>*> from, val<std::vector<Row>*> to) {
	val<std::vector<Row>> source(from), target(to);
	for (val<uint64_t> i = 0; i < source.size(); i = i + 1) {
		target.push_back(source[i]);
	}
	source.release();
	target.release();
}

val<uint64_t> appendTwice(val<std::string*> text, val<std::string*> suffix) {
	val<std::string> result(text), appended(suffix);
	result.append(appended);
	result.append(appended);
	result.append(constData("!"));
	val<uint64_t> size = result.size();
	result.release();
	appended.release();
	return size;
}

val<int64_t> checkedAt(val<std::vector<int64_t>*> pointer, val<uint64_t> index) {
	val<std::vector<int64_t>> values(pointer);
	val<int64_t> result = values.at(index);
	values.release();
	return result;
}

void emitContainers(const char* stem) {
	engine::NautilusEngine engine;
	engine.setSymbolNamer(aot::linkSymbolNamer());
	engine.setSymbolResolver(dlSymbolResolver());
	auto module = engine.createModule("containers");
	module.registerFunction("evens", evens);
	module.registerFunction("copy_rows", copyRows);
	module.registerFunction("append_twice", appendTwice);
	module.registerFunction("at", checkedAt);
	aot::emit(module.compile()).writeTo(stem);
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 3 && argc != 4) {
		std::fprintf(stderr, "usage: %s <inline> <calls> [<containers>]\n", argv[0]);
		return 1;
	}
	try {
		emitModule(true, "inlined", argv[1]);
		emitModule(false, "called", argv[2]);
		if (argc == 4) {
			emitContainers(argv[3]);
		}
	} catch (const std::exception& e) {
		std::fprintf(stderr, "%s\n", e.what());
		return 1;
	}
	return 0;
}
