#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <string>

namespace nautilus::nir {

enum class GraphFormat : uint8_t { Graphviz, Mermaid };

/// Draws the functions of @p m for `dump.graph`: one node per block and the edges between the blocks, or with
/// @p dataFlow one node per instruction, labelled with its text form and grouped by block, and also the edges from
/// every value to its uses. A module of either level can be drawn.
std::string printGraph(const Module& m, GraphFormat format, bool dataFlow);

} // namespace nautilus::nir
