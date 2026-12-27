#include "ProgramTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_func.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// Converted arguments and results of the calls that CallArgumentExecutionTest.cpp does not cover: NautilusFunctions,
// member functions, functions of other modules, and the arguments a registered function is called with.

namespace nautilus::engine {

namespace {

enum class Level : uint8_t { Low = 1, High = 200 };
enum class Offset : int8_t { Before = -128, None = 0, After = 127 };
enum Color : uint16_t { Red = 3, Blue = 65535 };

int64_t mixed(int8_t a, uint16_t b, double c, bool d) {
	return a * int64_t {1000000} + b * int64_t {10} + static_cast<int64_t>(c * 4) + d;
}

// ---- NautilusFunction -----------------------------------------------------------------------------------------------

auto halfFunction = NautilusFunction {"conversion_half", [](val<double> x) { return x / 2.0; }};
auto mixedFunction =
    NautilusFunction {"conversion_mixed", +[](val<int8_t> a, val<uint16_t> b, val<double> c, val<bool> d) {
	                      return static_cast<val<int64_t>>(a) * 1000000 + static_cast<val<int64_t>>(b) * 10 +
	                             static_cast<val<int64_t>>(c * 4) + static_cast<val<int64_t>>(d);
                      }};
auto otherLevel = NautilusFunction {"conversion_level", [](val<Level> level) {
	                                    val<Level> result = Level::Low;
	                                    if (level == Level::Low) {
		                                    result = Level::High;
	                                    }
	                                    return result;
                                    }};
auto store = NautilusFunction {"conversion_store", [](val<const int32_t*> from, val<double*> to, val<uint8_t> index) {
	                               to[index] = static_cast<val<double>>(val<const int32_t>(from[index]));
                               }};

static_assert(std::is_same_v<decltype(halfFunction(std::declval<val<int32_t>&>())), val<double>>);
static_assert(std::is_same_v<decltype(otherLevel(Level::Low)), val<Level>>);
template <typename Callable, typename... Arguments>
concept callable = requires(Callable& f, Arguments... arguments) { f(arguments...); };
static_assert(!callable<decltype(halfFunction)>);
static_assert(!callable<decltype(halfFunction), val<int32_t*>>);
static_assert(callable<decltype(halfFunction), val<bool>>);

} // namespace

TEST_CASE("NautilusFunction converts its arguments", "[call-argument][nautilus-function]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto doubles = stage.registerFunction(+[](val<int32_t> x, val<float*> fs, val<double*> out) {
			int slot = 0;
			out[slot++] = halfFunction(x);
			out[slot++] = halfFunction(static_cast<val<int8_t>>(x));
			out[slot++] = halfFunction(static_cast<val<uint64_t>>(x));
			out[slot++] = halfFunction(x > 0);
			out[slot++] = halfFunction(fs[1]);
			out[slot++] = halfFunction(3);
			out[slot++] = halfFunction(-0.5f);
			out[slot++] = halfFunction(true);
			out[slot++] = halfFunction(halfFunction(x));
			out[slot++] = halfFunction(fs[0] + 6);
			out[slot++] = halfFunction(mixedFunction(1, 0, 0, 0));
		});
		std::array<float, 2> fs {1, 2.5f};
		std::array<double, 11> out {};
		doubles(-3, fs.data(), out.data());
		CHECK(out == std::array<double, 11> {-1.5, -1.5, static_cast<double>(UINT64_MAX - 2) / 2, 0, 1.25, 1.5, -0.25,
		                                     0.5, -0.75, 3.5, 500000});

		auto mix = stage.registerFunction(+[](val<int32_t> x, val<int64_t*> l, val<bool*> b, val<int64_t*> out) {
			out[0] = mixedFunction(x, x, x, x);
			out[1] = mixedFunction(l[0], l[1], l[0], l[1]);
			out[2] = mixedFunction(300, -1, 0.25f, 256);
			out[3] = mixedFunction(b[0], b[1], b[0], b[1]);
			out[4] = mixedFunction(x + 1, x, 2.5, x == 0);
			return mixedFunction(static_cast<val<uint8_t>>(x), static_cast<val<int8_t>>(x), x, b[0]);
		});
		std::array<int64_t, 2> longs {(int64_t {1} << 40) + 200, -2};
		std::array<bool, 2> bools {true, false};
		for (const int32_t x : {0, 1, -1, 300, 65536, INT32_MIN, INT32_MAX - 1}) {
			CAPTURE(x);
			std::array<int64_t, 5> results {};
			CHECK(mix(x, longs.data(), bools.data(), results.data()) ==
			      mixed(static_cast<int8_t>(x), static_cast<uint16_t>(static_cast<int8_t>(x)), x, true));
			CHECK(results[0] == mixed(static_cast<int8_t>(x), static_cast<uint16_t>(x), x, x != 0));
			CHECK(results[1] == mixed(-56, 65534, static_cast<double>(longs[0]), true));
			CHECK(results[2] == mixed(44, 65535, 0.25, true));
			CHECK(results[3] == mixed(1, 0, 1, false));
			CHECK(results[4] == mixed(static_cast<int8_t>(x + 1), static_cast<uint16_t>(x), 2.5, x == 0));
		}
	});
}

TEST_CASE("NautilusFunction with enums and pointers", "[call-argument][nautilus-function]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto levels = stage.registerFunction(+[](val<Level> level, val<bool*> out) {
			out[0] = otherLevel(level) == level;
			out[1] = otherLevel(Level::Low) == Level::High;
			out[2] = otherLevel(static_cast<val<uint8_t>>(level)) == Level::Low;
			return otherLevel(otherLevel(level));
		});
		std::array<bool, 3> out {};
		CHECK(static_cast<Level>(levels(Level::Low, out.data())) == Level::Low);
		CHECK(out == std::array {false, true, false});
		CHECK(static_cast<Level>(levels(Level::High, out.data())) == Level::High);
		CHECK(out == std::array {false, true, true});

		auto copy = stage.registerFunction(+[](val<int32_t*> from, val<double*> to, val<int64_t> index) {
			store(from, to, 0);
			store(from, to, index);
		});
		std::array<int32_t, 3> from {1, 2, -3};
		std::array<double, 3> to {};
		copy(from.data(), to.data(), 256 + 2);
		CHECK(to == std::array<double, 3> {1, 0, -3});
	});
}

namespace {

/// Recursive, and called with other types than its own at every level.
val<int64_t> sumDown(val<int32_t> n, val<double> factor);
auto sumDownFunction = NautilusFunction {"conversion_sum_down", sumDown};
val<int64_t> sumDown(val<int32_t> n, val<double> factor) {
	if (n <= 0) {
		return 0;
	}
	const val<int64_t> rest = sumDownFunction(static_cast<val<int64_t>>(n) - 1, static_cast<val<float>>(factor));
	return rest + static_cast<val<int64_t>>(static_cast<val<double>>(n) * factor);
}

val<bool> isOdd(val<uint8_t> n);
val<bool> isEven(val<int64_t> n);
auto isOddFunction = NautilusFunction {"conversion_is_odd", isOdd};
auto isEvenFunction = NautilusFunction {"conversion_is_even", isEven};
val<bool> isOdd(val<uint8_t> n) {
	if (n == 0) {
		return false;
	}
	return isEvenFunction(n - 1);
}
val<bool> isEven(val<int64_t> n) {
	if (n == 0) {
		return true;
	}
	return isOddFunction(n - 1);
}

int32_t throwAt(int8_t x) {
	if (x == 3) {
		throw std::runtime_error("three");
	}
	return x;
}
auto countDown = NautilusFunction {"conversion_throwing", [](val<int64_t> x) { return invoke(throwAt, x) + 1; }};

} // namespace

TEST_CASE("Recursion with converted arguments", "[call-argument][nautilus-function]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto sum = stage.registerFunction(+[](val<uint8_t> n) { return sumDownFunction(n, 2); });
		CHECK(sum(0) == 0);
		CHECK(sum(1) == 2);
		CHECK(sum(200) == 200 * 201);

		auto even = stage.registerFunction(+[](val<int32_t> n) { return isEvenFunction(n); });
		CHECK(even(0));
		CHECK(even(200));
		CHECK_FALSE(even(201));
		CHECK_FALSE(even(257)); // 256 is 0 as a uint8_t, which is not odd

		auto throws = stage.registerFunction(+[](val<int32_t> x) { return countDown(x); });
		CHECK(throws(2) == 3);
		CHECK_THROWS_WITH(throws(3), "three");
		CHECK_THROWS_WITH(throws(259), "three");
		CHECK(throws(260) == 5);
	});
}

// ---- getFuncPtr -----------------------------------------------------------------------------------------------------

namespace {

val<int32_t> addOne(val<int32_t> x) {
	return x + 1;
}
val<int32_t> addTwo(val<int32_t> x) {
	return x + 2;
}
auto addOneFunction = NautilusFunction {"conversion_add_one", addOne};
auto addTwoFunction = NautilusFunction {"conversion_add_two", addTwo};

int32_t applyBoth(int32_t (*f)(int32_t), int32_t (*g)(int32_t), int16_t x) {
	return f(x) * 1000 + g(x);
}

} // namespace

TEST_CASE("Function pointers of two NautilusFunctions with one type", "[call-argument][nautilus-function]") {
	testing::forEachStage(
	    [](testing::Stage& stage) {
		    auto f = stage.registerFunction(+[](val<int64_t> x) {
			    auto one = addOneFunction.getFuncPtr();
			    auto two = addTwoFunction.getFuncPtr();
			    return static_cast<val<int64_t>>(invoke(applyBoth, one, two, x)) * 100 + one(x) + two(x);
		    });
		    CHECK(f(65536 + 5) == 600700 + 65542 + 65543);
	    },
	    {.evaluator = false}); // which has no address for a NautilusFunction
}

TEST_CASE("A function pointer lasts as long as its NautilusFunction", "[call-argument][nautilus-function]") {
	for (int round = 0; round < 200; ++round) {
		// more functions of one type than can have a pointer at a time
		NautilusFunction one {"conversion_local", addOne};
		NautilusFunction two {"conversion_local", addTwo};
		CHECK(applyBoth(nautilus::details::RawValueResolver<int32_t (*)(int32_t)>::getRawValue(one.getFuncPtr()),
		                nautilus::details::RawValueResolver<int32_t (*)(int32_t)>::getRawValue(two.getFuncPtr()),
		                1) == 2003);
		CHECK(static_cast<bool>(one.getFuncPtr() == one.getFuncPtr()));
	}
}

// ---- member functions -----------------------------------------------------------------------------------------------

namespace {

struct Account {
	int64_t balance = 100;
	Level level = Level::Low;

	int32_t get() {
		return static_cast<int32_t>(balance);
	}
	int64_t peek() const {
		return balance;
	}
	void deposit(int8_t amount, double factor) {
		balance += static_cast<int64_t>(amount * factor);
	}
	double scaled(double factor) const noexcept {
		return static_cast<double>(balance) * factor;
	}
	Level exchange(Level next) noexcept {
		return std::exchange(level, next);
	}
	bool withdraw(uint16_t amount) {
		if (amount > balance) {
			throw std::runtime_error("overdrawn");
		}
		balance -= amount;
		return balance == 0;
	}
};

static_assert(std::is_same_v<decltype(memberFunc<&Account::get>()(std::declval<val<Account*>&>())), val<int32_t>>);
static_assert(std::is_void_v<decltype(memberFunc<&Account::deposit>()(std::declval<val<Account*>&>(), 1, 2))>);

} // namespace

TEST_CASE("Member functions with arguments", "[call-argument][member-function]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto f = stage.registerFunction(
		    +[](val<Account*> account, val<const Account*> other, val<int32_t> x, val<double*> out) {
			    out[0] = memberFunc<&Account::get>()(account);
			    out[1] = memberFunc<&Account::peek>()(account); // as in C++, a pointer to const is enough
			    out[2] = memberFunc<&Account::peek>()(other);
			    memberFunc<&Account::deposit>()(account, x, x);
			    memberFunc<&Account::deposit>()(account, 257, 2);
			    out[3] = memberFunc<&Account::scaled>()(account, x);
			    out[4] = memberFunc<&Account::scaled>()(other, 0.5f);
			    return memberFunc<&Account::exchange>()(account, Level::High);
		    });
		Account account;
		const Account other {7};
		std::array<double, 5> out {};
		CHECK(static_cast<Level>(f(&account, &other, 3, out.data())) == Level::Low);
		CHECK(account.level == Level::High);
		CHECK(account.balance == 100 + 9 + 2);
		CHECK(out == std::array<double, 5> {100, 100, 7, 333, 3.5});

		auto withdraw = stage.registerFunction(+[](val<Account*> account, val<int32_t> amount) {
			return memberFunc<&Account::withdraw>()(account, amount);
		});
		CHECK_FALSE(withdraw(&account, 65536 + 11));
		CHECK_THROWS_WITH(withdraw(&account, 101), "overdrawn");
		CHECK(account.balance == 100);
		CHECK(withdraw(&account, 100));
	});
}

// ---- functions of other modules -------------------------------------------------------------------------------------

TEST_CASE("Imported functions convert their arguments", "[call-argument][modules]") {
	for (const std::string backend : {"interpreter", "asmjit", "cpp", "tbc", "tbc-jit", "mlir"}) {
		const auto available = testing::availableBackends();
		if (backend != "interpreter" && std::find(available.begin(), available.end(), backend) == available.end()) {
			continue; // the 0.3 tracer cannot record imported calls
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			auto exporter = engine.createModule("exporter");
			exporter.registerFunction("half", +[](val<double> x) { return x / 2.0; });
			exporter.registerFunction(
			    "other", +[](val<Level> level) {
				    val<Level> result = Level::Low;
				    if (level == Level::Low) {
					    result = Level::High;
				    }
				    return result;
			    });
			auto exported = exporter.compile();

			auto importer = engine.createModule("importer");
			auto half = importer.importFunction<double(double)>("exporter", "half");
			auto other = importer.importFunction<Level(Level)>("exporter", "other");
			static_assert(std::is_same_v<decltype(other(Level::Low)), val<Level>>);
			importer.registerFunction("run", std::function([half, other](val<int32_t> x, val<Level> level) {
				                          const val<bool> swapped =
				                              other(level) != level && other(Level::High) == Level::Low;
				                          return half(x) + half(3) * 100 + static_cast<val<double>>(swapped) * 1000;
			                          }));
			auto imported = importer.compile();
			auto run = imported.getFunction<double(int32_t, Level)>("run");
			CHECK(run(5, Level::Low) == 2.5 + 150 + 1000);
			CHECK(run(-1, Level::High) == -0.5 + 150 + 1000);
		}
	}
}

// ---- the arguments and results of registered functions --------------------------------------------------------------

namespace {

template <typename T>
void checkIdentity(testing::Stage& stage, const std::vector<T>& values) {
	// the arguments in front of the last one fill the registers
	auto identity = stage.registerFunction(+[](val<T> x) { return x; });
	auto last = stage.registerFunction(+[](val<int64_t> a, val<double> b, val<bool> c, val<int64_t> d, val<int64_t> e,
	                                       val<int64_t> f, val<int64_t> g, val<int64_t> h, val<int64_t> i, val<T> x) {
		val<T> result = x;
		if (static_cast<val<double>>(a + d + e + f + g + h + i) != b || !c) {
			result = static_cast<T>(0);
		}
		return result;
	});
	for (const T value : values) {
		CAPTURE(sizeof(T), static_cast<double>(value));
		CHECK(static_cast<T>(identity(value)) == value);
		CHECK(static_cast<T>(last(1, 28, true, 2, 3, 4, 5, 6, 7, value)) == value);
	}
}

template <typename T>
void checkInteger(testing::Stage& stage) {
	using Limits = std::numeric_limits<T>;
	checkIdentity<T>(stage, {T {0}, T {1}, static_cast<T>(-1), Limits::min(), Limits::max()});
}

} // namespace

TEST_CASE("Arguments and results of registered functions", "[call-argument]") {
	testing::forEachStage([](testing::Stage& stage) {
		checkInteger<int8_t>(stage);
		checkInteger<uint8_t>(stage);
		checkInteger<int16_t>(stage);
		checkInteger<uint16_t>(stage);
		checkInteger<uint32_t>(stage);
		checkInteger<int64_t>(stage);
		checkInteger<uint64_t>(stage);
		checkIdentity<float>(stage,
		                     {0, -1.5f, std::numeric_limits<float>::max(), std::numeric_limits<float>::infinity()});
		checkIdentity<double>(stage, {0, 1e-300, std::numeric_limits<double>::lowest()});
		checkIdentity<bool>(stage, {false, true});
		checkIdentity<Level>(stage, {Level::Low, Level::High, static_cast<Level>(255)});
		checkIdentity<Offset>(stage, {Offset::Before, Offset::None, Offset::After});
		checkIdentity<Color>(stage, {Red, Blue});

		// the caller converts as for any other function
		auto half = stage.registerFunction(+[](val<double> x, val<int8_t> narrow) { return x / 2.0 + narrow; });
		const int32_t three = 3;
		CHECK(half(three, static_cast<int8_t>(257)) == 2.5);
	});
}

TEST_CASE("A registered function with narrow arguments on the stack", "[call-argument]") {
	testing::forEachStage([](testing::Stage& stage) {
		// the first eight fill the integer registers; some ABIs (Apple arm64) pack those that follow by their size
		auto f =
		    stage.registerFunction(+[](val<int64_t> a, val<int64_t> b, val<int64_t> c, val<int64_t> d, val<int64_t> e,
		                               val<int64_t> f, val<int64_t> g, val<int64_t> h, val<bool> i, val<int8_t> j,
		                               val<bool> k, val<uint16_t> l, val<bool> m, val<int64_t*> out) {
			    out[0] = a + b + c + d + e + f + g + h;
			    out[1] = i;
			    out[2] = j;
			    out[3] = k;
			    out[4] = l;
			    out[5] = m;
		    });
		for (const bool flag : {false, true}) {
			std::array<int64_t, 6> out {};
			f(1, 2, 3, 4, 5, 6, 7, 8, flag, int8_t {-128}, !flag, uint16_t {65535}, flag, out.data());
			CHECK(out == std::array<int64_t, 6> {36, flag, -128, !flag, 65535, flag});
		}
	});
}

} // namespace nautilus::engine
