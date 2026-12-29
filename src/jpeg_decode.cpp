#include "lucent/jpeg.h"

#include "jpeg_tables.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace lucent::jpeg {
namespace {

using Bytes = std::span<const std::uint8_t>;

unsigned word(Bytes bytes, std::size_t at) {
  return (static_cast<unsigned>(bytes[at]) << 8U) | bytes[at + 1];
}

// Codes of one table: for each length the first code after its last one, and where its symbols
// start.
struct Codes {
  std::array<std::uint32_t, 16> limit{};
  std::array<std::int32_t, 16> offset{};
  std::vector<std::uint8_t> symbols;

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static std::optional<Codes> read(Bytes lengths, Bytes symbols) {
    Codes made;
    std::uint32_t next = 0;
    std::int32_t at = 0;
    for (std::size_t length = 0; length < 16; ++length) {
      made.offset[length] = at - static_cast<std::int32_t>(next);
      next += lengths[length];
      at += lengths[length];
      if (next > (std::uint32_t{2} << length)) {
        return std::nullopt;
      }
      made.limit[length] = next;
      next <<= 1U;
    }
    if (std::cmp_greater(at, symbols.size())) {
      return std::nullopt;
    }
    made.symbols.assign(symbols.begin(), symbols.begin() + at);
    return made;
  }
};

// The bits of a scan. Past its end they are zeros, and `spent` says so.
class Bits {
public:
  explicit Bits(Bytes bytes) : bytes_{bytes} {
  }

  unsigned one() {
    if (left_ == 0) {
      load();
    }
    --left_;
    return (static_cast<unsigned>(byte_) >> left_) & 1U;
  }
  // A value of `size` bits, those that begin with a zero below nothing.
  int value(unsigned size) {
    if (size == 0) {
      return 0;
    }
    int read = 0;
    for (unsigned bit = 0; bit < size; ++bit) {
      read = (read * 2) + static_cast<int>(one());
    }
    const int half = static_cast<int>(1U << (size - 1));
    return read < half ? read - (half * 2) + 1 : read;
  }
  // The next symbol; one past 255 where no code fits.
  unsigned symbol(const Codes &codes) {
    std::uint32_t code = 0;
    for (std::size_t length = 0; length < 16; ++length) {
      code = (code << 1U) | one();
      if (code < codes.limit[length]) {
        return codes.symbols[code + static_cast<std::uint32_t>(codes.offset[length])];
      }
    }
    return 256;
  }
  [[nodiscard]] bool spent() const {
    return spent_;
  }
  // Goes past the restart marker that has to come now.
  bool restart() {
    left_ = 0;
    if (at_ + 1 >= bytes_.size() || bytes_[at_] != 0xFF || bytes_[at_ + 1] < kRestart0 ||
        bytes_[at_ + 1] > kRestart7) {
      return false;
    }
    at_ += 2;
    return true;
  }

private:
  void load() {
    left_ = 8;
    byte_ = 0;
    if (at_ >= bytes_.size()) {
      spent_ = true;
      return;
    }
    if (bytes_[at_] == 0xFF) {
      if (at_ + 1 >= bytes_.size() || bytes_[at_ + 1] != 0) {
        spent_ = true;
        return;
      }
      byte_ = 0xFF;
      at_ += 2;
      return;
    }
    byte_ = bytes_[at_++];
  }

  Bytes bytes_;
  std::size_t at_ = 0;
  std::uint8_t byte_ = 0;
  unsigned left_ = 0;
  bool spent_ = false;
};

struct Component {
  unsigned id = 0;
  int across = 1; // blocks in a unit
  int down = 1;
  std::size_t quantiser = 0;
  std::size_t dc = 0;
  std::size_t ac = 0;
  int before = 0;
  int stride = 0;
  std::vector<std::uint8_t> plane;
};

using Table = std::array<int, kCells>;

const std::array<std::array<float, kBlock>, kBlock> &waves() {
  static const auto kWaves = [] {
    std::array<std::array<float, kBlock>, kBlock> made{};
    for (int place = 0; place < kBlock; ++place) {
      for (int wave = 0; wave < kBlock; ++wave) {
        const double height = wave == 0 ? std::numbers::sqrt2 / 4 : 0.5;
        made[static_cast<std::size_t>(place)][static_cast<std::size_t>(wave)] =
            static_cast<float>(height * std::cos(((2 * place) + 1) * wave * std::numbers::pi / 16));
      }
    }
    return made;
  }();
  return kWaves;
}

struct File {
  int width = 0;
  int height = 0;
  int across = 1;
  int down = 1;
  unsigned restart_every = 0;
  std::vector<Component> components;
  std::array<std::optional<Table>, 4> quantisers;
  std::array<std::optional<Codes>, 4> dc;
  std::array<std::optional<Codes>, 4> ac;
  Bytes scan;

  bool read(Bytes bytes, std::size_t max_pixels);
  bool draw();

private:
  bool read_segment(unsigned marker, Bytes body, std::size_t max_pixels);
  bool read_quantisers(Bytes body);
  bool read_codes(Bytes body);
  bool read_frame(Bytes body, std::size_t max_pixels);
  bool read_scan(Bytes body);
  bool draw_block(Bits &bits, Component &component, int left, int top) const;
};

bool File::read_quantisers(Bytes body) {
  while (!body.empty()) {
    const unsigned id = body[0];
    if (id > 3 || body.size() < 1 + kCells) {
      return false; // sixteen-bit steps belong to twelve-bit pictures
    }
    Table table{};
    for (std::size_t index = 0; index < kCells; ++index) {
      table[kZigzag[index]] = body[1 + index];
    }
    quantisers[id] = table;
    body = body.subspan(1 + kCells);
  }
  return true;
}

bool File::read_codes(Bytes body) {
  while (!body.empty()) {
    if (body.size() < 17 || (body[0] & 0x0FU) > 3 || body[0] > 0x13) {
      return false;
    }
    const unsigned id = body[0];
    auto made = Codes::read(body.subspan(1, 16), body.subspan(17));
    if (!made) {
      return false;
    }
    body = body.subspan(17 + made->symbols.size());
    (id < 0x10 ? dc : ac)[id & 0x0FU] = std::move(made);
  }
  return true;
}

bool File::read_frame(Bytes body, std::size_t max_pixels) {
  if (body.size() < 6 || body[0] != 8 || !components.empty()) {
    return false;
  }
  height = static_cast<int>(word(body, 1));
  width = static_cast<int>(word(body, 3));
  const std::size_t count = body[5];
  if ((count != 1 && count != 3) || body.size() < 6 + (count * 3) || width == 0 || height == 0 ||
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) > max_pixels) {
    return false;
  }
  for (std::size_t index = 0; index < count; ++index) {
    const Bytes entry = body.subspan(6 + (index * 3), 3);
    Component component;
    component.id = entry[0];
    // A component alone is stored block by block whatever it says.
    component.across = count == 1 ? 1 : entry[1] >> 4U;
    component.down = count == 1 ? 1 : static_cast<int>(entry[1] & 0x0FU);
    component.quantiser = entry[2];
    if (component.across < 1 || component.across > 4 || component.down < 1 || component.down > 4 ||
        component.quantiser > 3) {
      return false;
    }
    across = std::max(across, component.across);
    down = std::max(down, component.down);
    components.push_back(std::move(component));
  }
  for (Component &component : components) {
    if (across % component.across != 0 || down % component.down != 0) {
      return false;
    }
    const int units_across = (width + (across * kBlock) - 1) / (across * kBlock);
    const int units_down = (height + (down * kBlock) - 1) / (down * kBlock);
    component.stride = units_across * component.across * kBlock;
    component.plane.resize(static_cast<std::size_t>(component.stride) *
                           static_cast<std::size_t>(units_down * component.down * kBlock));
  }
  return true;
}

bool File::read_scan(Bytes body) {
  if (components.empty() || body.size() != 4 + (components.size() * 2) ||
      body[0] != components.size()) {
    return false;
  }
  for (std::size_t index = 0; index < components.size(); ++index) {
    Component &component = components[index];
    component.dc = body[2 + (index * 2)] >> 4U;
    component.ac = body[2 + (index * 2)] & 0x0FU;
    if (body[1 + (index * 2)] != component.id || component.dc > 3 || component.ac > 3 ||
        !dc[component.dc] || !ac[component.ac] || !quantisers[component.quantiser]) {
      return false;
    }
  }
  return true;
}

bool File::read_segment(unsigned marker, Bytes body, std::size_t max_pixels) {
  switch (marker) {
  case kQuantisers:
    return read_quantisers(body);
  case kHuffman:
    return read_codes(body);
  case kBaselineFrame:
  case kExtendedFrame:
    return read_frame(body, max_pixels);
  case kRestartInterval:
    if (body.size() != 2) {
      return false;
    }
    restart_every = word(body, 0);
    return true;
  default:
    // The other kinds of frame lie from C2 to CF; the rest says nothing about the picture.
    return marker < 0xC2 || marker > 0xCF;
  }
}

bool File::read(Bytes bytes, std::size_t max_pixels) {
  if (bytes.size() < 4 || bytes[0] != 0xFF || bytes[1] != kStart) {
    return false;
  }
  std::size_t at = 2;
  while (at + 4 <= bytes.size()) {
    if (bytes[at] != 0xFF) {
      return false;
    }
    const unsigned marker = bytes[at + 1];
    if (marker == 0xFF) {
      ++at;
      continue;
    }
    const std::size_t length = word(bytes, at + 2);
    if (length < 2 || at + 2 + length > bytes.size()) {
      return false;
    }
    const Bytes body = bytes.subspan(at + 4, length - 2);
    at += 2 + length;
    if (marker == kScan) {
      scan = bytes.subspan(at);
      return read_scan(body);
    }
    if (!read_segment(marker, body, max_pixels)) {
      return false;
    }
  }
  return false;
}

void put_cells(const std::array<float, kCells> &block, Component &component, int left, int top) {
  const auto &wave = waves();
  std::array<float, kCells> rows{};
  for (std::size_t row = 0; row < kBlock; ++row) {
    for (std::size_t x = 0; x < kBlock; ++x) {
      float sum = 0;
      for (std::size_t index = 0; index < kBlock; ++index) {
        sum += block[(row * kBlock) + index] * wave[x][index];
      }
      rows[(row * kBlock) + x] = sum;
    }
  }
  for (std::size_t y = 0; y < kBlock; ++y) {
    const std::size_t to =
        ((static_cast<std::size_t>(top) + y) * static_cast<std::size_t>(component.stride)) +
        static_cast<std::size_t>(left);
    for (std::size_t x = 0; x < kBlock; ++x) {
      float sum = 128.5F;
      for (std::size_t index = 0; index < kBlock; ++index) {
        sum += rows[(index * kBlock) + x] * wave[y][index];
      }
      component.plane[to + x] = static_cast<std::uint8_t>(std::clamp(sum, 0.0F, 255.0F));
    }
  }
}

bool File::draw_block(Bits &bits, Component &component, int left, int top) const {
  const auto &by = quantisers[component.quantiser];
  const auto &first_codes = dc[component.dc];
  const auto &other_codes = ac[component.ac];
  if (!by || !first_codes || !other_codes) {
    return false;
  }
  std::array<float, kCells> block{};
  const unsigned size = bits.symbol(*first_codes);
  if (size > 15) {
    return false;
  }
  component.before = std::clamp(component.before + bits.value(size), -65536, 65536);
  block[0] = static_cast<float>(component.before * (*by)[0]);
  for (std::size_t index = 1; index < kCells; ++index) {
    const unsigned symbol = bits.symbol(*other_codes);
    if (symbol > 255) {
      return false;
    }
    const unsigned bits_of_it = symbol & 0x0FU;
    if (bits_of_it == 0 && symbol != 0xF0) {
      break;
    }
    index += symbol >> 4U;
    if (index >= kCells) {
      return false;
    }
    const std::size_t cell = kZigzag[index];
    block[cell] = static_cast<float>(bits.value(bits_of_it) * (*by)[cell]);
  }
  put_cells(block, component, left, top);
  return true;
}

bool File::draw() {
  Bits bits{scan};
  const int units_across = (width + (across * kBlock) - 1) / (across * kBlock);
  const int units_down = (height + (down * kBlock) - 1) / (down * kBlock);
  const int units = units_across * units_down;
  for (int unit = 0; unit < units; ++unit) {
    if (restart_every > 0 && unit > 0 && static_cast<unsigned>(unit) % restart_every == 0) {
      if (!bits.restart()) {
        return false;
      }
      for (Component &component : components) {
        component.before = 0;
      }
    }
    for (Component &component : components) {
      for (int block = 0; block < component.across * component.down; ++block) {
        const int column = ((unit % units_across) * component.across) + (block % component.across);
        const int row = ((unit / units_across) * component.down) + (block / component.across);
        if (!draw_block(bits, component, column * kBlock, row * kBlock) || bits.spent()) {
          return false;
        }
      }
    }
  }
  return true;
}

std::uint8_t shade(float value) {
  return static_cast<std::uint8_t>(std::clamp(value + 0.5F, 0.0F, 255.0F));
}

} // namespace

std::optional<Picture> decode(std::span<const std::uint8_t> file, std::size_t max_pixels) {
  File read;
  if (!read.read(file, max_pixels) || !read.draw()) {
    return std::nullopt;
  }
  Picture picture{read.width, read.height, {}};
  picture.rgba.resize(static_cast<std::size_t>(read.width) * static_cast<std::size_t>(read.height) *
                      4);
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  const auto sample = [&read](std::size_t index, int x, int y) {
    const Component &component = read.components[index];
    const int column = x * component.across / read.across;
    const int row = y * component.down / read.down;
    return static_cast<float>(
        component
            .plane[(static_cast<std::size_t>(row) * static_cast<std::size_t>(component.stride)) +
                   static_cast<std::size_t>(column)]);
  };
  std::size_t to = 0;
  for (int y = 0; y < read.height; ++y) {
    for (int x = 0; x < read.width; ++x, to += 4) {
      const float light = sample(0, x, y);
      const bool grey = read.components.size() == 1;
      const float blue = grey ? 0 : sample(1, x, y) - 128;
      const float red = grey ? 0 : sample(2, x, y) - 128;
      picture.rgba[to] = shade(light + (1.402F * red));
      picture.rgba[to + 1] = shade(light - (0.344136F * blue) - (0.714136F * red));
      picture.rgba[to + 2] = shade(light + (1.772F * blue));
      picture.rgba[to + 3] = 255;
    }
  }
  return picture;
}

} // namespace lucent::jpeg
