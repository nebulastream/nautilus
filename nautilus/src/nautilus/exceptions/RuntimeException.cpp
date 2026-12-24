
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/exceptions/Stacktrace.hpp"

namespace nautilus {

RuntimeException::RuntimeException(std::string msg) : errorMessage(std::move(msg)), messageLength(errorMessage.size()) {
	auto stackStrace = printAndCollectCurrentStacktrace();
	errorMessage.append(stackStrace);
}

RuntimeException::~RuntimeException() noexcept = default;

const char* RuntimeException::what() const noexcept {
	return errorMessage.c_str();
}

std::string_view RuntimeException::message() const noexcept {
	return std::string_view(errorMessage).substr(0, messageLength);
}

} // namespace nautilus
