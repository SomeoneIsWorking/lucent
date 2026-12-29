// lucent/jpeg.h — small baseline JPEG pictures, for a short recording kept in memory and played
// back. Written here so that Lucent's core needs no library. The writer gives a complete JFIF file
// any viewer opens; the reader takes baseline Huffman files of one or three components, which is
// what the writer, cameras and most tools make, and refuses the rest.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace lucent::jpeg {

enum class Order : std::uint8_t { Rgba, Bgra };

// Four bytes a pixel, rows from the top. The fourth byte is not read.
struct Pixels {
  std::span<const std::uint8_t> bytes;
  int width = 0;
  int height = 0;
  Order order = Order::Rgba;
};

struct Picture {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba; // opaque
};

// `quality` is 1 to 100. Colour is kept at half the width and height, brightness at all of it.
// Empty when the pixels do not fill the size, or a side is under 1 or over 16384.
std::vector<std::uint8_t> encode(const Pixels &pixels, int quality);

// Nothing for a damaged file, one of another kind, or one of more than `max_pixels`.
std::optional<Picture> decode(std::span<const std::uint8_t> file,
                              std::size_t max_pixels = std::size_t{1} << 24U);

} // namespace lucent::jpeg
