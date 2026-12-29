// lucent/clip.h — the last seconds of a program as a small recording: pictures as JPEG and the
// sound under them, and the AVI file (Motion JPEG and PCM) that carries both. Every player and
// ffmpeg open the file; the frames also play back from memory without reading it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace lucent::clip {

struct Frame {
  double at = 0; // seconds from the clip's first picture
  std::vector<std::uint8_t> jpeg;
};

struct Clip {
  int width = 0;
  int height = 0;
  double seconds = 0; // how long it lasts, the last picture's own time included
  std::vector<Frame> frames;
  // Interleaved 16-bit samples, as long as the pictures; none where the rate is 0.
  int audio_rate = 0;
  int audio_channels = 0;
  std::vector<std::int16_t> audio;

  // The picture shown at a moment; nothing in a clip without one.
  [[nodiscard]] const Frame *frame_at(double second) const;
  // Its size in memory, which is about its size as a file.
  [[nodiscard]] std::size_t bytes() const;
};

// Writes the clip at `rate` pictures a second; a picture that stays is written once. False, with
// `error`, for a clip without pictures or a file that cannot be written.
bool write_avi(const Clip &clip, int rate, const std::filesystem::path &file, std::string &error);

// Reads a file `write_avi` made, for a form that did not record it. Nothing, with `error`, for
// any other.
std::optional<Clip> read_avi(const std::filesystem::path &file, std::string &error);

} // namespace lucent::clip
