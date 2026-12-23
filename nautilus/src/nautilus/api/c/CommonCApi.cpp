#include "nautilus/api/c/CApiInternal.hpp"
#include <cstdlib>
#include <cstring>

namespace nautilus::capi {

namespace {

struct LastError {
	NautilusStatus status = NAUTILUS_OK;
	std::string message;
};

LastError& lastError() noexcept {
	thread_local LastError error;
	return error;
}

} // namespace

void setError(NautilusStatus status, std::string message) noexcept {
	auto& error = lastError();
	error.status = status;
	// moving a string cannot throw, so recording an error never fails
	error.message = std::move(message);
}

NautilusStatus lastErrorStatus() noexcept {
	return lastError().status;
}

const std::string& lastErrorMessage() noexcept {
	return lastError().message;
}

NautilusString own(const std::string& str) {
	auto* data = static_cast<char*>(std::malloc(str.size() + 1));
	if (data == nullptr) {
		throw std::bad_alloc();
	}
	std::memcpy(data, str.c_str(), str.size() + 1);
	return NautilusString {data, str.size()};
}

const engine::ModuleOptions& optionsOf(NautilusOptionsRef options) noexcept {
	static const engine::ModuleOptions defaults;
	return options != nullptr ? options->options : defaults;
}

const char* nameOf(NautilusType type) noexcept {
	static constexpr const char* names[] = {"void", "bool", "i8",  "i16", "i32", "i64", "u8",
	                                        "u16",  "u32",  "u64", "f32", "f64", "ptr"};
	return type >= 0 && static_cast<size_t>(type) < std::size(names) ? names[type] : "?";
}

} // namespace nautilus::capi

using namespace nautilus::capi;

namespace {

/// Sets option @p name to what @p value produces, which may itself throw.
template <typename F>
NautilusStatus setOption(NautilusOptionsRef options, NautilusStringRef name, F&& value) {
	return status([&] {
		require(options != nullptr, "options is NULL");
		const auto key = std::string(view(name));
		require(!key.empty(), "the name of the option is empty");
		options->options.setOption(key, value());
	});
}

} // namespace

extern "C" {

uint32_t nautilus_c_api_version(void) {
	return NAUTILUS_C_API_VERSION;
}

void nautilus_string_dispose(NautilusString str) {
	std::free(str.data);
}

NautilusStatus nautilus_last_error_code(void) {
	return lastErrorStatus();
}

NautilusStringRef nautilus_last_error_message(void) {
	return borrow(lastErrorMessage());
}

NautilusOptionsRef nautilus_options_create(void) {
	return guarded<NautilusOptionsRef>(nullptr, [] { return new NautilusOpaqueOptions(); });
}

void nautilus_options_dispose(NautilusOptionsRef options) {
	delete options;
}

NautilusStatus nautilus_options_set_bool(NautilusOptionsRef options, NautilusStringRef name, bool value) {
	return setOption(options, name, [&] { return value; });
}

NautilusStatus nautilus_options_set_int(NautilusOptionsRef options, NautilusStringRef name, int32_t value) {
	return setOption(options, name, [&] { return static_cast<int>(value); });
}

NautilusStatus nautilus_options_set_double(NautilusOptionsRef options, NautilusStringRef name, double value) {
	return setOption(options, name, [&] { return value; });
}

NautilusStatus nautilus_options_set_string(NautilusOptionsRef options, NautilusStringRef name,
                                           NautilusStringRef value) {
	return setOption(options, name, [&] { return std::string(view(value)); });
}

} // extern "C"
