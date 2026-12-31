#pragma once

#include <cstdint>
#include <string>

/// An element that is not trivial, for the containers of Generator.cpp and LinkedTest.cpp.
struct Row {
	int64_t key;
	std::string text;
};
