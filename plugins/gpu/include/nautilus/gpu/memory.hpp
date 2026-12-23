#pragma once

#include "nautilus/gpu/runtime.hpp"
#include <cstddef>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

/// Memory that kernels can access (docs/gpu.md, "Memory").
namespace nautilus::gpu {

namespace details {

/// An allocation on a device, released with the object. Owns its bytes; not copyable.
class Allocation {
public:
	Allocation() = default;
	Allocation(size_t bytes, DeviceKind device, bool managed);
	~Allocation();
	Allocation(Allocation&& other) noexcept
	    : pointer_(std::exchange(other.pointer_, nullptr)), bytes_(std::exchange(other.bytes_, 0)),
	      device_(other.device_), managed_(other.managed_) {
	}
	Allocation& operator=(Allocation&& other) noexcept {
		std::swap(pointer_, other.pointer_);
		std::swap(bytes_, other.bytes_);
		std::swap(device_, other.device_);
		std::swap(managed_, other.managed_);
		return *this;
	}
	Allocation(const Allocation&) = delete;
	Allocation& operator=(const Allocation&) = delete;

	[[nodiscard]] void* get() const noexcept {
		return pointer_;
	}
	[[nodiscard]] DeviceKind device() const noexcept {
		return device_;
	}
	/// Copies between the host and `[offset, offset + bytes)`; throws GPUException for a range outside the allocation.
	void write(size_t offset, const void* source, size_t bytes);
	void read(size_t offset, void* target, size_t bytes) const;

private:
	void check(size_t offset, size_t bytes) const;

	void* pointer_ = nullptr;
	size_t bytes_ = 0;
	DeviceKind device_ = DeviceKind::Cpu;
	bool managed_ = false;
};

} // namespace details

/// `size` elements on the device, uninitialized. The pointer of `get()` is what a kernel receives; host code reaches
/// the elements through `copyFrom` and `copyTo`. Both wait for the launches the calling thread enqueued before them.
template <typename T>
    requires std::is_trivially_copyable_v<T>
class DeviceBuffer {
public:
	DeviceBuffer() = default;
	explicit DeviceBuffer(size_t size, DeviceKind device = defaultDevice())
	    : allocation_(size * sizeof(T), device, false), size_(size) {
	}
	/// A buffer that holds a copy of `values`.
	explicit DeviceBuffer(std::span<const T> values, DeviceKind device = defaultDevice())
	    : DeviceBuffer(values.size(), device) {
		copyFrom(values);
	}

	[[nodiscard]] T* get() const noexcept {
		return static_cast<T*>(allocation_.get());
	}
	[[nodiscard]] size_t size() const noexcept {
		return size_;
	}
	[[nodiscard]] DeviceKind device() const noexcept {
		return allocation_.device();
	}

	/// A copy of all elements.
	[[nodiscard]] std::vector<T> toVector() const {
		std::vector<T> values(size_);
		copyTo(values);
		return values;
	}

	/// Copies `values` to the elements from `offset` on; `values` must fit.
	void copyFrom(std::span<const T> values, size_t offset = 0) {
		allocation_.write(offset * sizeof(T), values.data(), values.size_bytes());
	}
	/// Fills `values` with the elements from `offset` on.
	void copyTo(std::span<T> values, size_t offset = 0) const {
		allocation_.read(offset * sizeof(T), values.data(), values.size_bytes());
	}

private:
	details::Allocation allocation_;
	size_t size_ = 0;
};

template <std::ranges::contiguous_range Range>
DeviceBuffer(const Range&) -> DeviceBuffer<std::ranges::range_value_t<Range>>;
template <std::ranges::contiguous_range Range>
DeviceBuffer(const Range&, DeviceKind) -> DeviceBuffer<std::ranges::range_value_t<Range>>;

/// `size` elements that the host and the device read and write through the same pointer. The host must not touch them
/// while a launch that uses them runs.
template <typename T>
    requires std::is_trivially_copyable_v<T>
class ManagedBuffer {
public:
	ManagedBuffer() = default;
	explicit ManagedBuffer(size_t size, DeviceKind device = defaultDevice())
	    : allocation_(size * sizeof(T), device, true), size_(size) {
	}

	[[nodiscard]] T* get() const noexcept {
		return static_cast<T*>(allocation_.get());
	}
	[[nodiscard]] T* data() const noexcept {
		return get();
	}
	[[nodiscard]] size_t size() const noexcept {
		return size_;
	}
	[[nodiscard]] DeviceKind device() const noexcept {
		return allocation_.device();
	}
	T& operator[](size_t index) const noexcept {
		return get()[index];
	}
	[[nodiscard]] T* begin() const noexcept {
		return get();
	}
	[[nodiscard]] T* end() const noexcept {
		return get() + size_;
	}

private:
	details::Allocation allocation_;
	size_t size_ = 0;
};

} // namespace nautilus::gpu
