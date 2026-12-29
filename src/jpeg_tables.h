// The constants of baseline JPEG (ITU-T T.81, annexes A and K) its writer and reader share.
#pragma once

#include <array>
#include <cstdint>

namespace lucent::jpeg {

inline constexpr int kBlock = 8;
inline constexpr std::size_t kCells = 64;

// The place in a block of the n-th coefficient of a file.
inline constexpr std::array<std::uint8_t, kCells> kZigzag{
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// How many Huffman codes there are of each length from 1 to 16, and their symbols in order.
using Lengths = std::array<std::uint8_t, 16>;

enum Marker : std::uint8_t {
  kStart = 0xD8,
  kEnd = 0xD9,
  kApp0 = 0xE0,
  kQuantisers = 0xDB,
  kBaselineFrame = 0xC0,
  kExtendedFrame = 0xC1,
  kHuffman = 0xC4,
  kScan = 0xDA,
  kRestartInterval = 0xDD,
  kRestart0 = 0xD0,
  kRestart7 = 0xD7,
};

} // namespace lucent::jpeg
