#include "lucent/jpeg.h"

#include "jpeg_tables.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace lucent::jpeg {
namespace {

constexpr int kMaxSide = 16384;

// Annex K's example tables: brightness, then colour.
constexpr std::array<std::array<std::uint8_t, kCells>, 2> kQuality50{
    {{16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
      14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
      18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
      49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99},
     {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
      99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
      99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99}}};

constexpr std::array<std::uint8_t, 12> kDcSymbols{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
constexpr std::array<Lengths, 2> kDcLengths{{{0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0},
                                             {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0}}};
constexpr std::array<Lengths, 2> kAcLengths{{{0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d},
                                             {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77}}};
constexpr std::array<std::array<std::uint8_t, 162>, 2> kAcSymbols{
    {{0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61,
      0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52,
      0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25,
      0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45,
      0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64,
      0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83,
      0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
      0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6,
      0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3,
      0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8,
      0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa},
     {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61,
      0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33,
      0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18,
      0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44,
      0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63,
      0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
      0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
      0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4,
      0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca,
      0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7,
      0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa}}};

struct Code {
  std::uint16_t bits = 0;
  std::uint8_t length = 0;
};
using Codes = std::array<Code, 256>;

constexpr Codes codes_of(const Lengths &lengths, std::span<const std::uint8_t> symbols) {
  Codes codes{};
  std::uint32_t next = 0;
  std::size_t at = 0;
  for (std::size_t length = 0; length < lengths.size(); ++length) {
    for (int count = 0; count < lengths[length]; ++count) {
      codes[symbols[at++]] = {static_cast<std::uint16_t>(next++),
                              static_cast<std::uint8_t>(length + 1)};
    }
    next <<= 1U;
  }
  return codes;
}

constexpr std::array<Codes, 2> kDcCodes{codes_of(kDcLengths[0], kDcSymbols),
                                        codes_of(kDcLengths[1], kDcSymbols)};
constexpr std::array<Codes, 2> kAcCodes{codes_of(kAcLengths[0], kAcSymbols[0]),
                                        codes_of(kAcLengths[1], kAcSymbols[1])};

using Block = std::array<float, kCells>;

// One pass of the DCT by Arai, Agui and Nakajima over eight values `step` apart. Its results are
// scaled by a factor of their place, which the quantiser below takes out.
void transform(Block &block, std::size_t first, std::size_t step) {
  const auto at = [&](std::size_t index) -> float & {
    return block[first + (index * step)];
  };
  const float sum07 = at(0) + at(7);
  const float dif07 = at(0) - at(7);
  const float sum16 = at(1) + at(6);
  const float dif16 = at(1) - at(6);
  const float sum25 = at(2) + at(5);
  const float dif25 = at(2) - at(5);
  const float sum34 = at(3) + at(4);
  const float dif34 = at(3) - at(4);

  const float outer = sum07 + sum34;
  const float outer_dif = sum07 - sum34;
  const float inner = sum16 + sum25;
  const float inner_dif = (sum16 - sum25 + outer_dif) * 0.707106781F;
  at(0) = outer + inner;
  at(4) = outer - inner;
  at(2) = outer_dif + inner_dif;
  at(6) = outer_dif - inner_dif;

  const float low = dif34 + dif25;
  const float middle = (dif25 + dif16) * 0.707106781F;
  const float high = dif16 + dif07;
  const float turn = (low - high) * 0.382683433F;
  const float low_turned = (low * 0.541196100F) + turn;
  const float high_turned = (high * 1.306562965F) + turn;
  const float plus = dif07 + middle;
  const float minus = dif07 - middle;
  at(5) = minus + low_turned;
  at(3) = minus - low_turned;
  at(1) = plus + high_turned;
  at(7) = plus - high_turned;
}

struct Quantiser {
  std::array<std::uint8_t, kCells> steps{}; // as the file has them, but in the block's order
  Block inverse{};
};

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
Quantiser quantiser(std::size_t table, int quality) {
  constexpr std::array<double, kBlock> kScale{1.0, 1.387039845, 1.306562965, 1.175875602,
                                              1.0, 0.785694958, 0.541196100, 0.275899379};
  const int scale = quality < 50 ? 5000 / quality : 200 - (quality * 2);
  Quantiser made;
  for (std::size_t cell = 0; cell < kCells; ++cell) {
    const int step = std::clamp(((kQuality50[table][cell] * scale) + 50) / 100, 1, 255);
    made.steps[cell] = static_cast<std::uint8_t>(step);
    made.inverse[cell] =
        static_cast<float>(1.0 / (step * 8.0 * kScale[cell / kBlock] * kScale[cell % kBlock]));
  }
  return made;
}

class Bits {
public:
  explicit Bits(std::vector<std::uint8_t> &out) : out_{out} {
  }

  void put(std::uint32_t bits, int length) {
    held_ = (held_ << static_cast<unsigned>(length)) | bits;
    count_ += length;
    while (count_ >= 8) {
      count_ -= 8;
      const auto byte = static_cast<std::uint8_t>(held_ >> static_cast<unsigned>(count_));
      out_.push_back(byte);
      if (byte == 0xFF) {
        out_.push_back(0);
      }
    }
  }
  void put(Code code) {
    put(code.bits, code.length);
  }
  // The rest of the last byte is ones.
  void finish() {
    if (count_ > 0) {
      put((1U << static_cast<unsigned>(8 - count_)) - 1U, 8 - count_);
    }
  }

private:
  std::vector<std::uint8_t> &out_;
  std::uint64_t held_ = 0;
  int count_ = 0;
};

// A value by its size in bits and those bits; one below nothing is stored less one.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void put_value(Bits &bits, const Codes &codes, unsigned zeros, int value) {
  const auto size = std::bit_width(static_cast<unsigned>(std::abs(value)));
  bits.put(codes[(zeros << 4U) | static_cast<unsigned>(size)]);
  const auto mask = (1U << static_cast<unsigned>(size)) - 1U;
  bits.put(static_cast<unsigned>(value < 0 ? value - 1 : value) & mask, static_cast<int>(size));
}

void put_block(Bits &bits, Block &block, const Quantiser &by, std::size_t table, int &before) {
  for (std::size_t row = 0; row < kBlock; ++row) {
    transform(block, row * kBlock, 1);
  }
  for (std::size_t column = 0; column < kBlock; ++column) {
    transform(block, column, kBlock);
  }
  std::array<int, kCells> values{};
  std::size_t last = 0;
  for (std::size_t index = 0; index < kCells; ++index) {
    const std::size_t cell = kZigzag[index];
    const float value = block[cell] * by.inverse[cell];
    // No code is longer: ten bits, and eleven for the difference of two first values.
    values[index] = std::clamp(static_cast<int>(value + (value < 0 ? -0.5F : 0.5F)), -1023, 1023);
    if (values[index] != 0) {
      last = index;
    }
  }
  put_value(bits, kDcCodes[table], 0, values[0] - before);
  before = values[0];
  unsigned zeros = 0;
  for (std::size_t index = 1; index <= last; ++index) {
    if (values[index] == 0) {
      ++zeros;
      continue;
    }
    for (; zeros > 15; zeros -= 16) {
      bits.put(kAcCodes[table][0xF0]);
    }
    put_value(bits, kAcCodes[table], zeros, values[index]);
    zeros = 0;
  }
  if (last < kCells - 1) {
    bits.put(kAcCodes[table][0x00]);
  }
}

struct Header {
  std::vector<std::uint8_t> &out;

  void byte(unsigned value) const {
    out.push_back(static_cast<std::uint8_t>(value));
  }
  void word(unsigned value) const {
    byte(value >> 8U);
    byte(value & 0xFFU);
  }
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void segment(std::uint8_t marker, std::size_t length) const {
    byte(0xFF);
    byte(marker);
    word(static_cast<unsigned>(length + 2));
  }
  void codes(unsigned id, const Lengths &lengths, std::span<const std::uint8_t> symbols) const {
    segment(kHuffman, 1 + lengths.size() + symbols.size());
    byte(id);
    out.insert(out.end(), lengths.begin(), lengths.end());
    out.insert(out.end(), symbols.begin(), symbols.end());
  }
};

void put_header(const Header &head, const Pixels &pixels,
                const std::array<Quantiser, 2> &quantisers) {
  head.byte(0xFF);
  head.byte(kStart);
  head.segment(kApp0, 14);
  for (const unsigned value : {0x4A, 0x46, 0x49, 0x46, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0}) {
    head.byte(value);
  }
  for (std::size_t table = 0; table < quantisers.size(); ++table) {
    head.segment(kQuantisers, 1 + kCells);
    head.byte(static_cast<unsigned>(table));
    for (const std::uint8_t cell : kZigzag) {
      head.byte(quantisers[table].steps[cell]);
    }
  }
  head.segment(kBaselineFrame, 15);
  head.byte(8);
  head.word(static_cast<unsigned>(pixels.height));
  head.word(static_cast<unsigned>(pixels.width));
  // Brightness twice as fine as the two colours, each with its tables.
  for (const unsigned value : {3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1}) {
    head.byte(value);
  }
  for (std::size_t table = 0; table < 2; ++table) {
    head.codes(static_cast<unsigned>(table), kDcLengths[table], kDcSymbols);
    head.codes(0x10U | static_cast<unsigned>(table), kAcLengths[table], kAcSymbols[table]);
  }
  head.segment(kScan, 10);
  for (const unsigned value : {3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0}) {
    head.byte(value);
  }
}

// Sixteen by sixteen pixels as four blocks of brightness and one of each colour. Past the edge the
// last pixel goes on.
struct Unit {
  std::array<Block, 4> light{};
  Block blue{};
  Block red{};
};

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void take_unit(const Pixels &pixels, int left, int top, Unit &unit) {
  const std::size_t red_at = pixels.order == Order::Rgba ? 0 : 2;
  unit.blue.fill(0);
  unit.red.fill(0);
  for (int y = 0; y < 2 * kBlock; ++y) {
    const auto row = static_cast<std::size_t>(std::min(top + y, pixels.height - 1)) *
                     static_cast<std::size_t>(pixels.width);
    for (int x = 0; x < 2 * kBlock; ++x) {
      const std::size_t at =
          (row + static_cast<std::size_t>(std::min(left + x, pixels.width - 1))) * 4;
      const auto red = static_cast<float>(pixels.bytes[at + red_at]);
      const auto green = static_cast<float>(pixels.bytes[at + 1]);
      const auto blue = static_cast<float>(pixels.bytes[at + 2 - red_at]);
      const auto block =
          (static_cast<std::size_t>(y / kBlock) * 2) + static_cast<std::size_t>(x / kBlock);
      const auto cell =
          (static_cast<std::size_t>(y % kBlock) * kBlock) + static_cast<std::size_t>(x % kBlock);
      const auto half =
          (static_cast<std::size_t>(y / 2) * kBlock) + static_cast<std::size_t>(x / 2);
      unit.light[block][cell] = (0.299F * red) + (0.587F * green) + (0.114F * blue) - 128.0F;
      unit.blue[half] += ((-0.168736F * red) - (0.331264F * green) + (0.5F * blue)) * 0.25F;
      unit.red[half] += ((0.5F * red) - (0.418688F * green) - (0.081312F * blue)) * 0.25F;
    }
  }
}

} // namespace

std::vector<std::uint8_t> encode(const Pixels &pixels, int quality) {
  std::vector<std::uint8_t> file;
  if (pixels.width < 1 || pixels.height < 1 || pixels.width > kMaxSide ||
      pixels.height > kMaxSide ||
      pixels.bytes.size() <
          static_cast<std::size_t>(pixels.width) * static_cast<std::size_t>(pixels.height) * 4) {
    return file;
  }
  const int kept = std::clamp(quality, 1, 100);
  const std::array<Quantiser, 2> quantisers{quantiser(0, kept), quantiser(1, kept)};
  put_header(Header{file}, pixels, quantisers);
  Bits bits{file};
  std::array<int, 3> before{};
  Unit unit;
  for (int top = 0; top < pixels.height; top += 2 * kBlock) {
    for (int left = 0; left < pixels.width; left += 2 * kBlock) {
      take_unit(pixels, left, top, unit);
      for (Block &block : unit.light) {
        put_block(bits, block, quantisers[0], 0, before[0]);
      }
      put_block(bits, unit.blue, quantisers[1], 1, before[1]);
      put_block(bits, unit.red, quantisers[1], 1, before[2]);
    }
  }
  bits.finish();
  file.push_back(0xFF);
  file.push_back(kEnd);
  return file;
}

} // namespace lucent::jpeg
