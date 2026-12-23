#pragma once

#include <string>

namespace nautilus::compiler {

/// The message of the exception that is being handled; call it inside a `catch (...)`. A `std::exception` gives its
/// `what()`, anything else a description naming its type.
std::string describeCurrentException();

} // namespace nautilus::compiler
