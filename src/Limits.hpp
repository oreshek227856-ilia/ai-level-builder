
#pragma once

#include <cstddef>

namespace lb {

// Maximum level coordinates in grid cells.
constexpr int kMaxX = 3000;
constexpr int kMaxY = 45;

// Highest object ID in the Geometry Dash 2.2 object set; shared by the scanner and raw-ID parser.
constexpr int kLastObjectID = 4539;

// Maximum number of objects in one placement operation.
constexpr std::size_t kMaxObjects = 1500;

// Input and parser workload limits.
constexpr std::size_t kMaxInputBytes = 64 * 1024;
constexpr std::size_t kMaxLines = 1024;
constexpr std::size_t kMaxLineBytes = 1024;
constexpr std::size_t kMaxExpandedCells = 6000;

} // namespace lb
