// The binary of the tool mode for NIR (text or image) has no translation unit of a user: its module comes from a file.

#include <nautilus/Engine.hpp>
#include <stdexcept>

void playground_register(nautilus::engine::NautilusModule&) {
	throw std::logic_error("this binary was built without a C++ module");
}
