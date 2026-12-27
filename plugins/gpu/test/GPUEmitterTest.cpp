#include "common/SourceDevice.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/options.hpp"
#include "partition/GpuPartition.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

// What the generator of the CUDA and Metal sources makes of single operations. The kernels are written as NIR, because
// a traced kernel shows the generator only what the passes in front of it leave, and run without a GPU (see
// SourceDevice.hpp).
namespace nautilus::gpu {

using Catch::Matchers::ContainsSubstring;

/// A module whose only launch is of `@<name> : (ptr, i64, i64) -> void`. `tables` may declare callees from #c3 on.
static nir::Module moduleOf(const std::string& kernel, const std::string& tables = {},
                            const std::string& parameters = "ptr, i64, i64", const std::string& name = "test") {
	const auto parsed = nir::parse(
	    "nir 1.0\n"
	    "callee #c0 = internal @\"" +
	    name + "\" : (" + parameters +
	    ") -> void\n"
	    "callee #c1 = intrinsic gpu.launch : (ptr, ptr, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, "
	    "ptr, i32 zext) -> void\n"
	    "callee #c2 = intrinsic gpu.thread_idx_x : () -> i32 zext attrs(noArgRead, noArgWrite, noOtherRead, "
	    "noOtherWrite, noUnwind, willReturn)\n" +
	    tables + R"(
func export @execute : (ptr) -> void {
^b0(%0: ptr):
  %1 = funcaddr #c0
  %2 = ptr.const null
  call #c1(%1, %2, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, %0, 3:i32) unwind caller
  ret
}
)" + kernel);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	for (const auto& d : parsed.verifierDiagnostics) {
		UNSCOPED_INFO(d.str());
	}
	REQUIRE(parsed.ok());
	return *parsed.module;
}

static std::string sourceOf(const nir::Module& module, DeviceKind kind) {
	return deviceSourceOf(module, kind, engine::Options());
}

/// What is between `before` and the next parenthesis in `source`.
static std::string nameAfter(const std::string& source, const std::string& before) {
	const auto start = source.find(before);
	REQUIRE(start != std::string::npos);
	const auto name = source.substr(start + before.size());
	return name.substr(0, name.find('('));
}

/// Runs the kernel of `module` on `threads` threads: its arguments are a copy of `data` in device memory and
/// `x` and `y`. Returns the data as the kernel left it.
template <typename T, size_t N>
static std::array<T, N> run(const nir::Module& module, DeviceKind kind, std::array<T, N> data, uint64_t x = 0,
                            uint64_t y = 0, uint32_t threads = 1) {
	testing::SourceDevice device(kind);
	runtime::DeviceSource source;
	source.source = sourceOf(module, kind);
	INFO(source.source);
	runtime::Kernel kernel;
	kernel.name = "test";
	kernel.params = {{true, 8}, {false, 8}, {false, 8}};
	const auto* head = kind == DeviceKind::Metal ? "kernel void " : "__global__ void ";
	source.kernels.push_back({nameAfter(source.source, head), kernel});
	const auto compiled = device.load(source);
	auto* memory = device.allocate(sizeof(data), false);
	device.copyToDevice(memory, data.data(), sizeof(data));
	uint64_t argv[] = {reinterpret_cast<uintptr_t>(memory), x, y};
	runtime::Launch launch;
	launch.kernel = compiled->kernels.front().get();
	launch.block = {threads, 1, 1};
	launch.argv = argv;
	device.launch(launch);
	device.copyToHost(data.data(), memory, sizeof(data));
	device.release(memory, false);
	return data;
}

/// The message with which the generator refuses a module.
static std::string refusalOf(const nir::Module& module, DeviceKind kind) {
	try {
		(void) sourceOf(module, kind);
	} catch (const GPUCompileError& e) {
		return e.what();
	}
	return "no error";
}

static DeviceKind anyKind() {
	return GENERATE(DeviceKind::Cuda, DeviceKind::Metal);
}

// ---- values --------------------------------------------------------------------------------------------------------

TEST_CASE("Device code converts values as C++ does") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = cmp.lt.s %1, %2
  %4 = cast.sext %3 : i64
  store %0, %4
  %6 = add %0, 8:i64
  %7 = cast.uitofp %1 : f32
  %8 = cast.bitcast %7 : i32
  %9 = cast.zext %8 : i64
  store %6, %9
  %11 = add %0, 16:i64
  %12 = cast.trunc %1 : i8
  %13 = cast.uitofp %12 : f32
  %14 = cast.fptoui %13 : i64
  store %11, %14
  %16 = add %0, 24:i64
  %17 = cast.trunc %2 : i32
  %18 = cast.bitcast %17 : f32
  %19 = add %18, 1:f32
  %20 = cast.fptosi %19 : i64
  store %16, %20
  %22 = add %0, 32:i64
  %23 = cast.sext %3 : i8
  %24 = cast.zext %23 : i64
  store %22, %24
  ret
}
)");
	const auto x = static_cast<uint64_t>(-3);
	const uint64_t y = std::bit_cast<uint32_t>(41.5f);
	const auto out = run(module, kind, std::array<uint64_t, 5> {}, x, y);
	CHECK(out[0] == ~0ull); // -3 < y, and the sign of a bool is its value
	CHECK(out[1] == std::bit_cast<uint32_t>(static_cast<float>(x)));
	CHECK(out[2] == static_cast<uint8_t>(x));
	CHECK(out[3] == 42);
	CHECK(out[4] == 0xFF);
	CHECK(run(module, kind, std::array<uint64_t, 5> {}, y, y)[0] == 0);
}

TEST_CASE("Device code converts between float and double") {
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = cast.bitcast %1 : f64
  %4 = cast.fptrunc %3 : f32
  %5 = cast.fpext %4 : f64
  store %0, %5
  %7 = add %0, 8:i64
  %8 = sub %3, %5
  store %7, %8
  %10 = add %0, 16:i64
  %11 = rem %3, 0.25:f64
  store %10, %11
  %13 = add %0, 24:i64
  %14 = cmp.lt %3, inf:f64
  %15 = select %14, nan(0x8000000000000):f64, 2:f64
  store %13, %15
  ret
}
)");
	const double x = 7.6; // not a float
	const auto out = run(module, DeviceKind::Cuda, std::array<double, 4> {}, std::bit_cast<uint64_t>(x));
	CHECK(out[0] == static_cast<double>(static_cast<float>(x)));
	CHECK(out[1] == x - static_cast<double>(static_cast<float>(x)));
	CHECK(out[1] != 0);
	CHECK(out[2] == std::fmod(x, 0.25));
	CHECK(std::isnan(out[3]));
	CHECK_THAT(refusalOf(module, DeviceKind::Metal), ContainsSubstring("NAUT-G007") && ContainsSubstring("double"));
}

/// The narrow operands of C++ are promoted to `int`, whose overflow is undefined: 0xFFFF * 0xFFFF is one.
TEST_CASE("Narrow integers wrap in device code") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = cast.trunc %1 : i16
  %4 = cast.trunc %2 : i16
  %5 = mul %3, %4
  store %0, %5
  %7 = add %0, 2:i64
  %8 = add %3, 7:i16
  store %7, %8
  %10 = add %0, 4:i64
  %11 = sub 1:i16, %4
  store %10, %11
  %13 = add %0, 6:i64
  %14 = cast.trunc %1 : i8
  %15 = cast.trunc %2 : i8
  %16 = add %14, %15
  %17 = cmp.lt.u %16, %14
  %18 = select %17, 100:i16, 200:i16
  store %13, %18
  ret
}
)");
	const uint64_t x = 0xFFFF, y = 0xFFFE;
	const auto out = run(module, kind, std::array<uint16_t, 4> {}, x, y);
	CHECK(out[0] == static_cast<uint16_t>(x * y));
	CHECK(out[1] == static_cast<uint16_t>(x + 7));
	CHECK(out[2] == static_cast<uint16_t>(1 - y));
	CHECK(out[3] == 100); // 0xFF + 0xFE carries
}

TEST_CASE("Logic on bools and the remainder of floats in device code") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = cmp.lt.s %1, 10:i64
  %4 = cmp.lt.s %2, 10:i64
  %5 = not %3
  %6 = and %5, %4
  %7 = not %6
  %8 = or %7, false:bool
  %9 = not %4
  %10 = and %8, %9
  %11 = select %6, 1:f32, 0:f32
  store %0, %11
  %13 = add %0, 4:i64
  %14 = select %8, 1:f32, 0:f32
  store %13, %14
  %16 = add %0, 8:i64
  %17 = select %10, 1:f32, 0:f32
  store %16, %17
  %19 = add %0, 12:i64
  %20 = cast.sitofp %1 : f32
  %21 = rem %20, 2.5:f32
  store %19, %21
  ret
}
)");
	for (const int64_t x : {-7, 12}) {
		for (const int64_t y : {3, 30}) {
			CAPTURE(x, y);
			const bool both = !(x < 10) && y < 10;
			const auto out =
			    run(module, kind, std::array<float, 4> {}, static_cast<uint64_t>(x), static_cast<uint64_t>(y));
			CHECK(out[0] == (both ? 1.0f : 0.0f));
			CHECK(out[1] == (both ? 0.0f : 1.0f));
			CHECK(out[2] == (!both && !(y < 10) ? 1.0f : 0.0f));
			CHECK(out[3] == std::fmod(static_cast<float>(x), 2.5f));
		}
	}
}

// ---- memory --------------------------------------------------------------------------------------------------------

TEST_CASE("Device code reads and writes values that are not aligned") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = add %0, 1:i64
  %4 = load %3 : i32 align 1
  %5 = add %0, 9:i64
  store %5, %4 align 1
  %7 = add %0, 18:i64
  %8 = load %7 : f32 align 2
  %9 = add %8, 0.5:f32
  %10 = add %0, 22:i64
  store %10, %9 align 2
  %12 = add %0, 27:i64
  store %12, %1 align 1
  %14 = load %12 : i64 align 1
  %15 = add %0, 40:i64
  store %15, %14
  %17 = load %3 : i16 align 1
  %18 = add %0, 49:i64
  store %18, %17 align 1
  ret
}
)");
	std::array<uint8_t, 56> data {};
	const uint32_t word = 0x12345678;
	const float value = 3.25f;
	std::memcpy(data.data() + 1, &word, 4);
	std::memcpy(data.data() + 18, &value, 4);
	const uint64_t x = 0x1122334455667788;
	auto expected = data;
	std::memcpy(expected.data() + 9, &word, 4);
	const float sum = value + 0.5f;
	std::memcpy(expected.data() + 22, &sum, 4);
	std::memcpy(expected.data() + 27, &x, 8);
	std::memcpy(expected.data() + 40, &x, 8);
	std::memcpy(expected.data() + 49, &word, 2);
	REQUIRE(run(module, kind, data, x) == expected);
}

/// The slots of a function are the thread's own: what one thread stores in them another one does not see.
TEST_CASE("Device code has stack slots") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
  alloca 32 align 8
  alloca 4 align 4
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = call #c2()
  %4 = cast.zext %3 : i64
  %5 = alloca 0
  %6 = mul %4, 8:i64
  %7 = add %5, %6
  store %5, 1:i64
  %9 = add %5, 8:i64
  store %9, 1:i64
  store %7, %1
  %12 = load %5 : i64
  %13 = load %9 : i64
  %14 = sub %12, %13
  %15 = alloca 1
  store %15, %3
  %17 = load %15 : i32
  %18 = cast.zext %17 : i64
  %19 = mul %18, 100:i64
  %20 = add %14, %19
  %21 = add %0, %6
  store %21, %20
  ret
}
)");
	const uint64_t x = 5;
	REQUIRE(run(module, kind, std::array<uint64_t, 2> {}, x, 0, 2) == std::array<uint64_t, 2> {x - 1, 100 + 1 - x});
}

TEST_CASE("Device code reads the data objects of its module") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = call #c2()
  %4 = cast.zext %3 : i64
  %5 = data.addr #d0
  %6 = mul %4, 4:i64
  %7 = add %5, %6
  %8 = load %7 : i32
  %9 = data.addr #d1
  %10 = add %9, %4
  %11 = load %10 : i8
  %12 = cast.zext %11 : i32
  %13 = add %8, %12
  %14 = add %0, %6
  store %14, %13
  ret
}
)",
	                             "data #d0 align 8 = x\"01000000ff00000000010000ffffff7f\"\n"
	                             "data #d1 align 1 = x\"0a141eff\"\n");
	REQUIRE(run(module, kind, std::array<uint32_t, 4> {}, 0, 0, 4) ==
	        std::array<uint32_t, 4> {1 + 10, 255 + 20, 256 + 30, 0x7FFFFFFF + 255u});
}

// ---- pointers ------------------------------------------------------------------------------------------------------

TEST_CASE("Device code compares pointers and passes them on") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = ptr.const null
  %4 = add %0, %1
  %5 = add %0, %2
  %6 = cmp.lt %4, %5
  %7 = select %6, %4, %5
  %8 = cmp.eq %4, %5
  %9 = select %8, %3, %7
  %10 = call #c3(%9, %0)
  store %10, 7:i64
  %12 = cast.ptrtoint %5 : i64
  %13 = cast.ptrtoint %0 : i64
  %14 = sub %12, %13
  %15 = cast.ptrtoint %3 : i64
  %16 = add %14, %15
  %17 = add %0, 24:i64
  store %17, %16
  %19 = cmp.eq %3, %3
  %20 = cast.zext %19 : i64
  %21 = add %0, 32:i64
  store %21, %20
  ret
}

func @orElse : (ptr, ptr) -> ptr {
^b0(%0: ptr, %1: ptr):
  %2 = ptr.const null
  %3 = cmp.ne %0, %2
  condbr %3, ^b1, ^b2
^b1:
  ret %0
^b2:
  ret %1
}
)",
	                             "callee #c3 = internal @orElse : (ptr, ptr) -> ptr\n");
	using Data = std::array<uint64_t, 5>;
	CHECK(run(module, kind, Data {}, 8, 16) == Data {0, 7, 0, 16, 1});
	CHECK(run(module, kind, Data {}, 16, 8) == Data {0, 7, 0, 8, 1});
	CHECK(run(module, kind, Data {}, 16, 16) == Data {7, 0, 0, 16, 1}); // null, so the other pointer
}

/// CUDA has one address space; on Metal a pointer in memory would have none.
TEST_CASE("Pointers in memory exist on CUDA only") {
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
  alloca 24 align 8
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = alloca 0
  %4 = add %0, %1
  store %3, %4
  %6 = load %3 : ptr
  store %6, 5:i64
  %8 = add %3, 9:i64
  store %8, %0 align 1
  %10 = load %8 : ptr align 1
  store %10, 6:i64
  %12 = cast.ptrtoint %0 : i64
  %13 = add %12, %2
  %14 = cast.inttoptr %13 : ptr
  store %14, 7:i64
  ret
}
)");
	using Data = std::array<uint64_t, 3>;
	CHECK(run(module, DeviceKind::Cuda, Data {}, 8, 16) == Data {6, 5, 7});

	const auto store = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  store %0, %0
  ret
}
)");
	CHECK_THAT(refusalOf(store, DeviceKind::Metal),
	           ContainsSubstring("NAUT-G008") && ContainsSubstring("stores a pointer to memory"));
	const auto load = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = load %0 : ptr
  store %3, 1:i64
  ret
}
)");
	CHECK_THAT(refusalOf(load, DeviceKind::Metal),
	           ContainsSubstring("NAUT-G008") && ContainsSubstring("loads a pointer from memory"));
	const auto fromInteger = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = cast.inttoptr %1 : ptr
  store %3, 1:i64
  ret
}
)");
	CHECK_THAT(refusalOf(fromInteger, DeviceKind::Metal),
	           ContainsSubstring("NAUT-G008") && ContainsSubstring("from an integer"));
}

TEST_CASE("A pointer has one address space on Metal") {
	const auto message = [](const char* pointers, const char* tables = "") {
		return refusalOf(moduleOf(std::string(R"(
func @test : (ptr, i64, i64) -> void {
  alloca 8 align 8
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = alloca 0
  %4 = data.addr #d0
  %5 = cmp.lt.u %1, %2
)") + pointers + "  %7 = load %6 : i64\n  store %0, %7\n  ret\n}\n",
		                          std::string("data #d0 align 8 = x\"0102030405060708\"\n") + tables),
		                 DeviceKind::Metal);
	};
	CHECK_THAT(message("  %6 = select %5, %0, %3\n"),
	           ContainsSubstring("NAUT-G008") && ContainsSubstring("device memory on one path and thread-local"));
	CHECK_THAT(message("  %6 = select %5, %4, %0\n"),
	           ContainsSubstring("NAUT-G008") && ContainsSubstring("constant memory on one path and device"));
	// the same choice within one space
	CHECK(message("  %6 = select %5, %3, %3\n") == "no error");

	const auto returning = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
  alloca 8 align 8
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = alloca 0
  store %3, %1
  %5 = call #c3(%0, %3, %2)
  %6 = load %5 : i64
  store %0, %6
  ret
}

func @choose : (ptr, ptr, i64) -> ptr {
^b0(%0: ptr, %1: ptr, %2: i64):
  %3 = cmp.eq %2, 0:i64
  condbr %3, ^b1, ^b2
^b1:
  ret %0
^b2:
  ret %1
}
)",
	                                "callee #c3 = internal @choose : (ptr, ptr, i64) -> ptr\n");
	CHECK_THAT(refusalOf(returning, DeviceKind::Metal),
	           ContainsSubstring("'choose'") && ContainsSubstring("returns pointers into different address spaces"));
	CHECK(run(returning, DeviceKind::Cuda, std::array<uint64_t, 1> {3}, 9, 0)[0] == 3);
	CHECK(run(returning, DeviceKind::Cuda, std::array<uint64_t, 1> {3}, 9, 1)[0] == 9);
}

/// On Metal the generator writes one function per combination of address spaces.
TEST_CASE("A device function takes pointers of every address space") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
  alloca 8 align 8
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = alloca 0
  store %3, %1
  %5 = data.addr #d0
  %6 = call #c3(%0)
  %7 = call #c3(%3)
  %8 = call #c3(%5)
  %9 = add %6, %7
  %10 = add %9, %8
  store %0, %10
  ret
}

func @twice : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = load %0 : i64
  %2 = add %1, %1
  ret %2
}
)",
	                             "data #d0 align 8 = x\"0700000000000000\"\n"
	                             "callee #c3 = internal @twice : (ptr) -> i64\n");
	CHECK(run(module, kind, std::array<uint64_t, 1> {1000}, 50)[0] == 2 * (1000 + 50 + 7));
	const auto source = sourceOf(module, kind);
	CHECK((source.find("twice_3(") != std::string::npos) == (kind == DeviceKind::Metal));
}

// ---- control flow --------------------------------------------------------------------------------------------------

/// The arguments of an edge are assigned at once.
TEST_CASE("A loop that exchanges its variables") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  br ^b1(%1, %2, 0:i64, 0:i64)
^b1(%4: i64, %5: i64, %6: i64, %7: i64):
  %8 = add %7, 1:i64
  %9 = cmp.lt.u %8, 6:i64
  condbr %9, ^b1(%5, %4, %4, %8), ^b2
^b2:
  store %0, %4
  %12 = add %0, 8:i64
  store %12, %5
  %14 = add %0, 16:i64
  store %14, %6
  ret
}
)");
	uint64_t a = 3, b = 4, last = 0;
	for (uint64_t i = 0; ++i < 6;) {
		last = a;
		std::swap(a, b);
	}
	CHECK(run(module, kind, std::array<uint64_t, 3> {}, 3, 4) == std::array<uint64_t, 3> {a, b, last});
}

/// The loop is repeated from the middle of its body, behind the code that the other path still has to run.
TEST_CASE("A loop that continues early") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.u %4, %1
  condbr %6, ^b2, ^b5
^b2:
  %8 = add %4, 1:i64
  %9 = band %4, 3:i64
  %10 = cmp.eq %9, 0:i64
  condbr %10, ^b1(%8, %5), ^b3
^b3:
  %12 = add %5, %4
  %13 = cmp.lt.u %2, %12
  condbr %13, ^b4, ^b1(%8, %12)
^b4:
  store %0, %8
  %16 = add %0, 8:i64
  store %16, %12
  ret
^b5:
  store %0, 0:i64
  %20 = add %0, 8:i64
  store %20, %5
  ret
}
)");
	for (const uint64_t limit : {5ull, 1000ull}) {
		uint64_t sum = 0, stopped = 0;
		for (uint64_t i = 0; i < 20; ++i) {
			if (i % 4 == 0) {
				continue;
			}
			sum += i;
			if (sum > limit) {
				stopped = i + 1;
				break;
			}
		}
		CHECK(run(module, kind, std::array<uint64_t, 2> {}, 20, limit) == std::array<uint64_t, 2> {stopped, sum});
	}
}

/// Two loops into each other's middle are a state machine, whose jumps may be unconditional and without arguments.
TEST_CASE("Irreducible control flow with plain jumps") {
	const auto kind = anyKind();
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = cmp.eq %1, 0:i64
  condbr %3, ^b1, ^b2
^b1:
  %5 = load %0 : i64
  %6 = add %5, 1:i64
  store %0, %6
  br ^b2
^b2:
  %9 = load %0 : i64
  %10 = mul %9, 2:i64
  store %0, %10
  %12 = cmp.lt.u %10, %2
  condbr %12, ^b1, ^b3
^b3:
  ret
}
)");
	for (const uint64_t skip : {0ull, 1ull}) {
		uint64_t value = 3;
		for (bool first = skip != 0; first || value < 50; first = false) {
			value = (first ? value : value + 1) * 2;
		}
		CHECK(run(module, kind, std::array<uint64_t, 1> {3}, skip, 50)[0] == value);
	}
	CHECK_THAT(sourceOf(module, kind), ContainsSubstring("switch"));
}

// ---- names and limits ----------------------------------------------------------------------------------------------

TEST_CASE("The names of device functions become identifiers") {
	const auto module = moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = call #c3(%1)
  %4 = call #c4(%3)
  %5 = call #c5(%4)
  %6 = call #c6(%5)
  store %0, %6
  ret
}

func @"2nd" : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 1:i64
  ret %1
}

func @"a::b" : (i64) -> i64 {
^b0(%0: i64):
  %1 = mul %0, 10:i64
  ret %1
}

func @"a__b" : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 2:i64
  ret %1
}

func @min : (i64) -> i64 {
^b0(%0: i64):
  %1 = mul %0, 10:i64
  ret %1
}
)",
	                             "callee #c3 = internal @\"2nd\" : (i64) -> i64\n"
	                             "callee #c4 = internal @\"a::b\" : (i64) -> i64\n"
	                             "callee #c5 = internal @\"a__b\" : (i64) -> i64\n"
	                             "callee #c6 = internal @min : (i64) -> i64\n");
	const auto kind = anyKind();
	CHECK(run(module, kind, std::array<uint64_t, 1> {}, 4)[0] == ((4 + 1) * 10 + 2) * 10);
	const auto source = sourceOf(module, kind);
	for (const char* name : {" k_2nd(", " a__b(", " a__b_2(", " min_kernel("}) {
		CHECK_THAT(source, ContainsSubstring(name));
	}
}

/// The name that the generated source gives to a function that is called `name` in the program.
static std::string deviceNameOf(const std::string& name, DeviceKind kind) {
	const auto source = sourceOf(moduleOf(R"(
func @test : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = call #c3(%1)
  store %0, %3
  ret
}

func @")" + name + R"(" : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}
)",
	                                      "callee #c3 = internal @\"" + name + "\" : (i64) -> i64\n"),
	                             kind);
	INFO(source);
	return nameAfter(source, "NAUT_FN u64 ");
}

TEST_CASE("Functions keep their names unless the source or its language uses them") {
	const auto kind = anyKind();
	for (const std::string name : {"vecAdd", "divideI64", "sumRange", "add_2", "blockSum", "x", "myFloat3", "Min",
	                               "values", "kernelOf", "atomics", "twice_i64", "sum_f32"}) {
		CHECK(deviceNameOf(name, kind) == name);
	}
	const std::vector<std::string> cpp = {"asm", "and", "nullptr", "char16_t", "int8_t", "size_t", "requires", "M_PI"};
	const std::vector<std::string> cuda = {"threadIdx", "blockDim", "atomicAdd", "make_int3", "float3",
	                                       "tex2D",     "sincos",   "rsqrtf",    "norm3d",    "cyl_bessel_i0"};
	const std::vector<std::string> metal = {"kernel",   "threadgroup", "simd_ballot",  "atomic_load_explicit",
	                                        "float4x4", "texture2d",   "packed_half2", "popcount",
	                                        "is_same"};
	// Of both dialects in both, so that a program has the same names on every device.
	const std::vector<std::string> generated = {"v0",     "data0", "slot0",     "u8",      "i64",
	                                            "block_", "naut",  "naut_args", "NAUT_FN", "NautThread"};
	for (const auto& names : {cpp, cuda, metal, generated}) {
		for (const auto& name : names) {
			CHECK(deviceNameOf(name, kind) == name + "_kernel");
		}
	}
	// names of the compiler
	CHECK(deviceNameOf("_", kind) == "k___kernel");
	CHECK(deviceNameOf("__syncthreads", kind) == "k___syncthreads");
}

/// Compiles functions with such names in a program that uses values, data and the thread index, so that those names
/// have their other meaning in the same source.
TEST_CASE("Names that the source uses itself name kernels and functions") {
	const std::string name = GENERATE("v3", "v5", "data0", "slot0", "u64", "naut", "asm", "and", "nullptr", "int8_t",
	                                  "char16_t", "uint3", "threadIdx", "blockDim", "fabs", "_");
	const auto kind = anyKind();
	INFO(name);
	const auto module = moduleOf("func @\"" + name + R"(" : (ptr, i64, i64) -> void {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = call #c2()
  %4 = cast.zext %3 : i64
  %5 = data.addr #d0
  %6 = load %5 : i64
  %7 = add %6, %4
  %8 = add %7, %1
  %9 = call #c3(%8)
  store %0, %9
  ret
}

func @")" + name + R"(_kernel" : (i64) -> i64 {
^b0(%0: i64):
  %1 = mul %0, 10:i64
  ret %1
}
)",
	                             "data #d0 align 8 = x\"0700000000000000\"\n"
	                             "callee #c3 = internal @\"" +
	                                 name + "_kernel\" : (i64) -> i64\n",
	                             "ptr, i64, i64", name);
	CHECK(run(module, kind, std::array<uint64_t, 1> {}, 4)[0] == (7 + 4) * 10);
}

TEST_CASE("Metal binds 31 buffers at most") {
	const auto kernelWith = [](int pointers) {
		std::string parameters, arguments;
		for (int i = 0; i < pointers; ++i) {
			parameters += (i > 0 ? ", " : "") + std::string("ptr");
			arguments += (i > 0 ? ", %" : "%") + std::to_string(i) + ": ptr";
		}
		return moduleOf("func @test : (" + parameters + ") -> void {\n^b0(" + arguments +
		                    "):\n  store %0, 1:i64\n  ret\n}\n",
		                {}, parameters);
	};
	CHECK(refusalOf(kernelWith(31), DeviceKind::Metal) == "no error");
	CHECK_THAT(refusalOf(kernelWith(32), DeviceKind::Metal),
	           ContainsSubstring("NAUT-G007") && ContainsSubstring("30 pointer parameters"));
	CHECK(refusalOf(kernelWith(32), DeviceKind::Cuda) == "no error");
}

// ---- what device code may not contain ------------------------------------------------------------------------------

TEST_CASE("Rules of device code that tracing does not break") {
	const auto kind = anyKind();
	const auto refusal = [&](const std::string& body, const std::string& tables = {}) {
		return refusalOf(
		    moduleOf("func @test : (ptr, i64, i64) -> void {\n^b0(%0: ptr, %1: i64, %2: i64):\n" + body + "  ret\n}\n",
		             tables),
		    kind);
	};
	CHECK_THAT(refusal("  %3 = call.indirect %0(%1) : (i64) -> i64\n  store %0, %3\n"),
	           ContainsSubstring("NAUT-G003") && ContainsSubstring("function pointer"));
	CHECK_THAT(refusal("  %3 = bind.addr #b0\n  store %3, %1\n", "binding #b0 = \"state\" : i64 size 8 align 8\n"),
	           ContainsSubstring("NAUT-G003") && ContainsSubstring("runtime binding"));
	const std::string shared = "callee #c3 = intrinsic gpu.shared_alloca : (i32 zext, i32 zext, i32 zext) -> ptr\n";
	CHECK_THAT(refusal("  %3 = cast.trunc %1 : i32\n  %4 = call #c3(%3, 8:i32, -1:i32) unwind caller\n"
	                   "  store %4, %1\n",
	                   shared),
	           ContainsSubstring("NAUT-G006") && ContainsSubstring("not a constant"));
	// two arrays of 1 GiB
	CHECK_THAT(refusal("  %3 = call #c3(1073741824:i32, 8:i32, -1:i32) unwind caller\n"
	                   "  %4 = call #c3(1073741824:i32, 8:i32, -1:i32) unwind caller\n"
	                   "  store %3, %1\n  store %4, %1\n",
	                   shared),
	           ContainsSubstring("NAUT-G006") && ContainsSubstring("too much shared memory"));
}

/// Every kernel that calls a function finds the function's array at the same place, behind which its own begins.
TEST_CASE("Kernels that share a function with a shared array") {
	const auto kind = anyKind();
	const auto parsed = nir::parse(R"(nir 1.0
callee #c0 = internal @first : (ptr) -> void
callee #c1 = intrinsic gpu.launch : (ptr, ptr, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, ptr, i32 zext) -> void
callee #c2 = intrinsic gpu.shared_alloca : (i32 zext, i32 zext, i32 zext) -> ptr
callee #c3 = internal @second : (ptr) -> void
callee #c4 = internal @scratch : () -> ptr

func export @execute : (ptr) -> void {
^b0(%0: ptr):
  %1 = funcaddr #c0
  %2 = ptr.const null
  call #c1(%1, %2, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, %0, 1:i32) unwind caller
  %4 = funcaddr #c3
  call #c1(%4, %2, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, %0, 1:i32) unwind caller
  ret
}

func @scratch : () -> ptr {
^b0:
  %0 = call #c2(24:i32, 8:i32, -1:i32) unwind caller
  ret %0
}

func @first : (ptr) -> void {
^b0(%0: ptr):
  %1 = call #c4() unwind caller
  store %1, 1:i64
  %3 = load %1 : i64
  store %0, %3
  ret
}

func @second : (ptr) -> void {
^b0(%0: ptr):
  %1 = call #c4() unwind caller
  %2 = call #c2(16:i32, 16:i32, -1:i32) unwind caller
  store %1, 2:i64
  store %2, 3:i64
  %5 = load %1 : i64
  store %0, %5
  ret
}
)");
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.ok());
	const auto source = sourceOf(*parsed.module, kind);
	INFO(source);
	// `scratch` is at 0 in both; the array of `second` is behind its 24 bytes, at the next multiple of 16
	const std::string name = kind == DeviceKind::Metal ? "naut.shared" : "naut_shared";
	CHECK_THAT(source, ContainsSubstring(name + " + 0u") && ContainsSubstring(name + " + 32u"));
	if (kind == DeviceKind::Metal) { // each kernel declares what it needs, in units of 16 bytes
		CHECK_THAT(source, ContainsSubstring("ulong2 naut_shared[2]") && ContainsSubstring("ulong2 naut_shared[3]"));
	} else {
		CHECK_THAT(source, ContainsSubstring("u8 naut_shared[48]"));
	}
}

/// The launch names its kernel by an address, which may have come through a cast and over the edges of the host code.
TEST_CASE("The kernel of a launch is found behind the values that carry its address") {
	const auto parse = [](const std::string& host, const std::string& block, const std::string& address) {
		auto parsed = nir::parse(R"(nir 1.0
callee #c0 = internal @one : (ptr) -> void
callee #c1 = intrinsic gpu.launch : (ptr, ptr, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, ptr, i32 zext) -> void
callee #c2 = internal @two : (ptr) -> void

func export @execute : (ptr, bool zext) -> void {
^b0(%0: ptr, %1: bool):
  %2 = ptr.const null
  %3 = funcaddr #c0
)" + host + "^" + block + "(" + address +
		                         R"(: ptr):
  call #c1()" + address + R"(, %2, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, %0, 1:i32) unwind caller
  ret
}

func @one : (ptr) -> void {
^b0(%0: ptr):
  store %0, 1:i64
  ret
}

func @two : (ptr) -> void {
^b0(%0: ptr):
  store %0, 2:i64
  ret
}
)");
		INFO((parsed.error ? parsed.error->str() : std::string()));
		REQUIRE(parsed.ok());
		return *parsed.module;
	};
	CHECK_THAT(sourceOf(parse("  condbr %1, ^b1, ^b2(%3)\n^b1:\n  br ^b2(%3)\n", "b2", "%6"), DeviceKind::Cuda),
	           ContainsSubstring("void one(") && !ContainsSubstring("void two("));
	CHECK_THAT(sourceOf(parse("  condbr %1, ^b2(%3), ^b1\n^b1:\n  br ^b2(%3)\n", "b2", "%6"), DeviceKind::Cuda),
	           ContainsSubstring("void one("));
	const std::string chosen = "chosen at run time";
	const std::string both = "  %4 = funcaddr #c2\n";
	CHECK_THAT(refusalOf(parse(both + "  condbr %1, ^b1, ^b2(%3)\n^b1:\n  br ^b2(%4)\n", "b2", "%7"), DeviceKind::Cuda),
	           ContainsSubstring("NAUT-G002") && ContainsSubstring(chosen));
	CHECK_THAT(refusalOf(parse("  br ^b1(%0)\n", "b1", "%5"), DeviceKind::Cuda), ContainsSubstring(chosen));
	CHECK_THAT(refusalOf(parse(both + "  %5 = select %1, %3, %4\n  br ^b1(%5)\n", "b1", "%7"), DeviceKind::Cuda),
	           ContainsSubstring(chosen));
}

TEST_CASE("A kernel returns nothing") {
	const auto parsed = nir::parse(R"(nir 1.0
callee #c0 = internal @returns : (ptr) -> i64
callee #c1 = intrinsic gpu.launch : (ptr, ptr, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, ptr, i32 zext) -> void

func export @execute : (ptr) -> void {
^b0(%0: ptr):
  %1 = funcaddr #c0
  %2 = ptr.const null
  call #c1(%1, %2, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, 1:i32, %0, 1:i32) unwind caller
  ret
}

func @returns : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = load %0 : i64
  ret %1
}
)");
	REQUIRE(parsed.ok());
	CHECK_THAT(refusalOf(*parsed.module, anyKind()), ContainsSubstring("NAUT-G002") && ContainsSubstring("'returns'") &&
	                                                     ContainsSubstring("returns a value"));
}

} // namespace nautilus::gpu
