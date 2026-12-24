#include "CApiTestUtil.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/gpu.h"
#include <catch2/catch_test_macros.hpp>
#include <vector>

namespace nautilus::capi::test {

TEST_CASE("gpu C API: devices", "[gpu][c-api]") {
	CHECK(nautilus_gpu_device_is_available(NAUTILUS_GPU_DEVICE_CPU));
	CHECK(nautilus_gpu_device_is_available(NAUTILUS_GPU_DEVICE_EMULATOR));
	CHECK_FALSE(nautilus_gpu_device_is_available(99));

	NautilusGpuDeviceInfo info {};
	REQUIRE(nautilus_gpu_device_info(NAUTILUS_GPU_DEVICE_EMULATOR, &info) == NAUTILUS_OK);
	CHECK(info.name.length > 0);
	CHECK(info.max_threads_per_block > 0);
	nautilus_string_dispose(info.name);

	NautilusGpuDevice device = -1;
	REQUIRE(nautilus_gpu_device_of(withOption("gpu.device", "emulator").get(), &device) == NAUTILUS_OK);
	CHECK(device == NAUTILUS_GPU_DEVICE_EMULATOR);
	CHECK(nautilus_gpu_device_of(withOption("gpu.device", "abacus").get(), &device) != NAUTILUS_OK);
}

TEST_CASE("gpu C API: buffers and a launch", "[gpu][c-api]") {
	constexpr uint32_t threads = 8;
	const auto buffer = nautilus_gpu_buffer_create(NAUTILUS_GPU_DEVICE_EMULATOR, threads * sizeof(int32_t), false);
	REQUIRE(buffer != nullptr);
	std::vector<int32_t> values = {1, 2, 3, 4, 5, 6, 7, 8};
	REQUIRE(nautilus_gpu_buffer_write(buffer, 0, values.data(), threads * sizeof(int32_t)) == NAUTILUS_OK);
	CHECK(nautilus_gpu_buffer_write(buffer, 4, values.data(), threads * sizeof(int32_t)) ==
	      NAUTILUS_ERROR_INVALID_ARGUMENT);

	const auto options = withOption("gpu.device", "emulator");
	const Engine engine(nautilus_engine_create(options.get()));
	const Module module(nautilus_module_create());
	const auto kernel = addFunction(module, "kernel", NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_PTR, NAUTILUS_TYPE_I32});
	const auto index = nautilus_build_call_intrinsic(kernel, str("gpu.thread_idx_x"), nullptr, 0);
	const auto place = nautilus_build_offset(
	    kernel, nautilus_build_param(kernel, 0),
	    nautilus_build_binary(kernel, NAUTILUS_OP_MUL, nautilus_build_cast(kernel, index, NAUTILUS_TYPE_I64),
	                          nautilus_build_int(kernel, NAUTILUS_TYPE_I64, sizeof(int32_t))));
	const auto old = nautilus_build_load(kernel, NAUTILUS_TYPE_I32, place);
	nautilus_build_store(kernel, place,
	                     nautilus_build_binary(kernel, NAUTILUS_OP_MUL, old, nautilus_build_param(kernel, 1)));
	nautilus_build_return_void(kernel);
	INFO(lastError());
	REQUIRE(nautilus_function_finish(kernel) == NAUTILUS_OK);

	const auto host = addFunction(module, "host", NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_PTR, NAUTILUS_TYPE_I32});
	const auto slots = nautilus_build_alloca(host, 16, 8);
	const auto offset = nautilus_build_int(host, NAUTILUS_TYPE_I64, 8);
	nautilus_build_store(host, slots, nautilus_build_param(host, 0));
	nautilus_build_store(host, nautilus_build_offset(host, slots, offset), nautilus_build_param(host, 1));
	const auto u32 = [&](uint32_t value) {
		return nautilus_build_int(host, NAUTILUS_TYPE_U32, value);
	};
	const std::vector<NautilusValue> arguments = {nautilus_build_function_address(host, kernel),
	                                              nautilus_build_pointer(host, nullptr),
	                                              u32(1),
	                                              u32(1),
	                                              u32(1),
	                                              u32(threads),
	                                              u32(1),
	                                              u32(1),
	                                              slots,
	                                              u32(2)};
	nautilus_build_call_intrinsic(host, str("gpu.launch"), arguments.data(), arguments.size());
	REQUIRE(nautilus_function_finish(host) == NAUTILUS_OK);

	NautilusGpuStatistics before {}, after {};
	nautilus_gpu_statistics(&before);
	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	const NautilusScalar call[] = {nautilus_scalar_ptr(nautilus_gpu_buffer_data(buffer)), nautilus_scalar_i32(3)};
	NautilusScalar result {};
	REQUIRE(nautilus_executable_call(executable.get(), str("host"), call, 2, &result) == NAUTILUS_OK);
	REQUIRE(nautilus_gpu_wait() == NAUTILUS_OK);
	nautilus_gpu_statistics(&after);
	CHECK(after.launches == before.launches + 1);

	REQUIRE(nautilus_gpu_buffer_read(buffer, 0, values.data(), threads * sizeof(int32_t)) == NAUTILUS_OK);
	CHECK(values == std::vector<int32_t> {3, 6, 9, 12, 15, 18, 21, 24});
	nautilus_gpu_buffer_dispose(buffer);
	nautilus_gpu_buffer_dispose(nullptr);
}

} // namespace nautilus::capi::test
