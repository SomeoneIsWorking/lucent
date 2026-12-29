#include "lucent/clip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <string_view>

namespace lucent::clip {
namespace {

// The parts of the file this module writes, at fixed places: the header list, then `movi` with one
// chunk of sound and one of picture for each picture, then the index.
constexpr std::string_view kPicture = "00dc";
constexpr std::string_view kSound = "01wb";
constexpr std::uint32_t kHasIndex = 0x10;
constexpr std::uint32_t kInterleaved = 0x100;
constexpr std::uint32_t kKeyFrame = 0x10;
constexpr std::size_t kMaxFile = std::size_t{1} << 28U;

using Bytes = std::vector<std::uint8_t>;

void put(Bytes &out, std::string_view text) {
  out.insert(out.end(), text.begin(), text.end());
}
void put16(Bytes &out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>(value));
  out.push_back(static_cast<std::uint8_t>(value >> 8U));
}
void put32(Bytes &out, std::size_t value) {
  put16(out, static_cast<std::uint32_t>(value & 0xFFFFU));
  put16(out, static_cast<std::uint32_t>((value >> 16U) & 0xFFFFU));
}
void set32(Bytes &out, std::size_t at, std::size_t value) {
  for (std::size_t byte = 0; byte < 4; ++byte) {
    out[at + byte] = static_cast<std::uint8_t>(value >> (byte * 8));
  }
}

// A chunk or list whose size is known only when it ends.
class Open {
public:
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  Open(Bytes &out, std::string_view id, std::string_view kind = {}) : out_{out} {
    put(out, id);
    at_ = out.size();
    put32(out, 0);
    put(out, kind);
  }
  void close() {
    set32(out_, at_, out_.size() - at_ - 4);
    if (out_.size() % 2 != 0) {
      out_.push_back(0);
    }
  }

private:
  Bytes &out_;
  std::size_t at_ = 0;
};

struct Shape {
  std::size_t width = 0;
  std::size_t height = 0;
  std::size_t rate = 0;
  std::size_t pictures = 0;
  std::size_t largest = 0;
  std::size_t sound_rate = 0;
  std::size_t frame_bytes = 0; // of one sample of every channel
  std::size_t channels = 0;
  std::size_t samples = 0;
};

void put_stream(Bytes &out, const Shape &shape, bool sound) {
  Open list{out, "LIST", "strl"};
  Open header{out, "strh"};
  put(out, sound ? std::string_view{"auds\0\0\0\0", 8} : std::string_view{"vidsMJPG"});
  put32(out, 0); // flags
  put32(out, 0); // priority and language
  put32(out, 0); // initial frames
  put32(out, sound ? shape.frame_bytes : 1);
  put32(out, sound ? shape.sound_rate * shape.frame_bytes : shape.rate);
  put32(out, 0); // start
  put32(out, sound ? shape.samples : shape.pictures);
  put32(out, shape.largest);
  put32(out, 0xFFFFFFFFU); // quality: the default
  put32(out, sound ? shape.frame_bytes : 0);
  put32(out, 0);
  put16(out, sound ? 0 : static_cast<std::uint32_t>(shape.width));
  put16(out, sound ? 0 : static_cast<std::uint32_t>(shape.height));
  header.close();
  Open format{out, "strf"};
  if (sound) {
    put16(out, 1); // PCM
    put16(out, static_cast<std::uint32_t>(shape.channels));
    put32(out, shape.sound_rate);
    put32(out, shape.sound_rate * shape.frame_bytes);
    put16(out, static_cast<std::uint32_t>(shape.frame_bytes));
    put16(out, 16);
  } else {
    put32(out, 40);
    put32(out, shape.width);
    put32(out, shape.height);
    put16(out, 1);
    put16(out, 24);
    put(out, "MJPG");
    put32(out, shape.width * shape.height * 3);
    for (int left = 0; left < 4; ++left) {
      put32(out, 0);
    }
  }
  format.close();
  list.close();
}

void put_header(Bytes &out, const Shape &shape) {
  Open list{out, "LIST", "hdrl"};
  Open header{out, "avih"};
  put32(out, 1'000'000 / shape.rate);
  put32(out, (shape.largest * shape.rate) + (shape.sound_rate * shape.frame_bytes));
  put32(out, 0);
  put32(out, kHasIndex | kInterleaved);
  put32(out, shape.pictures);
  put32(out, 0);
  put32(out, shape.samples > 0 ? 2 : 1);
  put32(out, shape.largest);
  put32(out, shape.width);
  put32(out, shape.height);
  for (int left = 0; left < 4; ++left) {
    put32(out, 0);
  }
  header.close();
  put_stream(out, shape, false);
  if (shape.samples > 0) {
    put_stream(out, shape, true);
  }
  list.close();
}

struct Entry {
  std::string_view id;
  std::uint32_t flags = 0;
  std::size_t at = 0;
  std::size_t size = 0;
};

Shape shape_of(const Clip &clip, int rate) {
  Shape shape;
  shape.width = static_cast<std::size_t>(clip.width);
  shape.height = static_cast<std::size_t>(clip.height);
  shape.rate = static_cast<std::size_t>(rate);
  shape.pictures =
      std::max(static_cast<std::size_t>(std::llround(clip.seconds * rate)), std::size_t{1});
  for (const Frame &frame : clip.frames) {
    shape.largest = std::max(shape.largest, frame.jpeg.size());
  }
  if (clip.audio_rate > 0 && clip.audio_channels > 0) {
    shape.sound_rate = static_cast<std::size_t>(clip.audio_rate);
    shape.channels = static_cast<std::size_t>(clip.audio_channels);
    shape.frame_bytes = shape.channels * 2;
    shape.samples = clip.audio.size() / shape.channels;
  }
  return shape;
}

Bytes file_of(const Clip &clip, int rate) {
  const Shape shape = shape_of(clip, rate);
  Bytes out;
  out.reserve(clip.bytes() + (shape.pictures * 64) + 1024);
  Open riff{out, "RIFF", "AVI "};
  put_header(out, shape);
  Open movie{out, "LIST", "movi"};
  const std::size_t base = out.size() - 4;
  std::vector<Entry> index;
  const Frame *shown = nullptr;
  for (std::size_t picture = 0; picture < shape.pictures; ++picture) {
    const std::size_t from = shape.samples * picture / shape.pictures * shape.channels;
    const std::size_t to = shape.samples * (picture + 1) / shape.pictures * shape.channels;
    if (to > from) {
      index.push_back({kSound, kKeyFrame, out.size() - base, (to - from) * 2});
      Open chunk{out, kSound};
      for (std::size_t sample = from; sample < to; ++sample) {
        put16(out, static_cast<std::uint16_t>(clip.audio[sample]));
      }
      chunk.close();
    }
    // Half a step on, so that a picture that came a moment late still has its place.
    const Frame *now = clip.frame_at((static_cast<double>(picture) + 0.5) / rate);
    const bool other = now != shown;
    index.push_back(
        {kPicture, other ? kKeyFrame : 0U, out.size() - base, other ? now->jpeg.size() : 0});
    Open chunk{out, kPicture};
    if (other) {
      out.insert(out.end(), now->jpeg.begin(), now->jpeg.end());
      shown = now;
    }
    chunk.close();
  }
  movie.close();
  Open old_index{out, "idx1"};
  for (const Entry &entry : index) {
    put(out, entry.id);
    put32(out, entry.flags);
    put32(out, entry.at);
    put32(out, entry.size);
  }
  old_index.close();
  riff.close();
  return out;
}

using View = std::span<const std::uint8_t>;

std::size_t get32(View bytes, std::size_t at) {
  return bytes[at] | (std::size_t{bytes[at + 1]} << 8U) | (std::size_t{bytes[at + 2]} << 16U) |
         (std::size_t{bytes[at + 3]} << 24U);
}
std::size_t get16(View bytes, std::size_t at) {
  return bytes[at] | (std::size_t{bytes[at + 1]} << 8U);
}
bool is(View bytes, std::string_view id) {
  return bytes.size() >= id.size() && std::equal(id.begin(), id.end(), bytes.begin());
}

struct Chunk {
  View id;
  View body;
};

// The next chunk, taken off `bytes`.
std::optional<Chunk> next_chunk(View &bytes) {
  if (bytes.size() < 8) {
    return std::nullopt;
  }
  const std::size_t size = get32(bytes, 4);
  if (size > bytes.size() - 8) {
    return std::nullopt;
  }
  const Chunk chunk{bytes.first(4), bytes.subspan(8, size)};
  bytes = bytes.subspan(std::min(bytes.size(), 8 + size + (size % 2)));
  return chunk;
}

struct Reading {
  Clip clip;
  double step = 0;
  std::size_t pictures = 0;

  void take(View bytes, int depth);
  void take_one(const Chunk &chunk);
};

void Reading::take_one(const Chunk &chunk) {
  const View body = chunk.body;
  if (is(chunk.id, "avih") && body.size() >= 40) {
    step = static_cast<double>(get32(body, 0)) / 1e6;
    clip.width = static_cast<int>(get32(body, 32) & 0xFFFFU);
    clip.height = static_cast<int>(get32(body, 36) & 0xFFFFU);
  } else if (is(chunk.id, "strf") && body.size() == 16 && get16(body, 0) == 1 &&
             get16(body, 14) == 16) {
    clip.audio_channels = static_cast<int>(get16(body, 2));
    clip.audio_rate = static_cast<int>(get32(body, 4) & 0xFFFFFFU);
  } else if (is(chunk.id, kPicture)) {
    if (!body.empty()) {
      clip.frames.push_back(
          {static_cast<double>(pictures) * step, Bytes{body.begin(), body.end()}});
    }
    ++pictures;
  } else if (is(chunk.id, kSound)) {
    for (std::size_t at = 0; at + 1 < body.size(); at += 2) {
      clip.audio.push_back(static_cast<std::int16_t>(get16(body, at)));
    }
  }
}

void Reading::take(View bytes, int depth) {
  while (const auto chunk = next_chunk(bytes)) {
    if (!is(chunk->id, "LIST")) {
      take_one(*chunk);
    } else if (chunk->body.size() >= 4 && depth < 4) {
      take(chunk->body.subspan(4), depth + 1);
    }
  }
}

} // namespace

const Frame *Clip::frame_at(double second) const {
  if (frames.empty()) {
    return nullptr;
  }
  const auto after = std::ranges::upper_bound(frames, second, {}, &Frame::at);
  return after == frames.begin() ? &frames.front() : &*std::prev(after);
}

std::size_t Clip::bytes() const {
  std::size_t sum = audio.size() * sizeof(std::int16_t);
  for (const Frame &frame : frames) {
    sum += frame.jpeg.size();
  }
  return sum;
}

bool write_avi(const Clip &clip, int rate, const std::filesystem::path &file, std::string &error) {
  if (clip.frames.empty() || rate < 1 || clip.width < 1 || clip.height < 1) {
    error = "the recording has no pictures";
    return false;
  }
  if (clip.bytes() > kMaxFile || clip.seconds * rate > 1e6) {
    error = "the recording is too long for its file";
    return false;
  }
  const Bytes bytes = file_of(clip, rate);
  std::ofstream out{file, std::ios::binary | std::ios::trunc};
  std::ranges::copy(bytes, std::ostreambuf_iterator<char>{out});
  out.close();
  if (!out) {
    error = "cannot write the recording";
    return false;
  }
  return true;
}

std::optional<Clip> read_avi(const std::filesystem::path &file, std::string &error) {
  std::error_code failed;
  const auto size = std::filesystem::file_size(file, failed);
  std::ifstream in{file, std::ios::binary};
  if (failed || !in || size > kMaxFile * 2) {
    error = "cannot read the recording";
    return std::nullopt;
  }
  const Bytes bytes{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
  const View all{bytes};
  Reading reading;
  if (bytes.size() >= 12 && is(all, "RIFF") && is(all.subspan(8), "AVI ")) {
    reading.take(all.subspan(12), 0);
  }
  reading.clip.seconds = static_cast<double>(reading.pictures) * reading.step;
  if (reading.clip.frames.empty() || reading.step <= 0) {
    error = "the file is no recording";
    return std::nullopt;
  }
  return std::move(reading.clip);
}

} // namespace lucent::clip
