// A picture survives JPEG, a damaged one is refused, the recorder keeps the last seconds within its
// bytes, and the file gives back what went into it.
#include "lucent/clip.h"
#include "lucent/clip_recorder.h"
#include "lucent/jpeg.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

namespace jpeg = lucent::jpeg;
namespace clip = lucent::clip;

// Slopes of three colours with a hard edge, moved by `shift`.
std::vector<std::uint8_t> picture(int width, int height, int shift) {
  std::vector<std::uint8_t> made;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const bool box = (x + shift) % width < width / 3 && y > height / 2;
      made.push_back(static_cast<std::uint8_t>(box ? 230 : x * 255 / width));
      made.push_back(static_cast<std::uint8_t>(box ? 40 : y * 255 / height));
      made.push_back(static_cast<std::uint8_t>(box ? 30 : 128));
      made.push_back(7);
    }
  }
  return made;
}

double difference(const std::vector<std::uint8_t> &one, const std::vector<std::uint8_t> &other) {
  assert(one.size() == other.size());
  double sum = 0;
  for (std::size_t at = 0; at < one.size(); ++at) {
    if (at % 4 != 3) {
      sum += std::abs(one[at] - other[at]);
    }
  }
  return sum / (static_cast<double>(one.size()) * 0.75);
}

void pictures_survive() {
  for (const auto &[width, height] : {std::pair{64, 48}, {1, 1}, {17, 33}, {240, 135}}) {
    const auto pixels = picture(width, height, 0);
    const auto file = jpeg::encode({pixels, width, height}, 90);
    const auto back = jpeg::decode(file);
    assert(back && back->width == width && back->height == height);
    // Colour is kept at half the size, so the box's edge weighs more the smaller the picture is.
    assert(difference(pixels, back->rgba) < (width < 64 ? 9 : 4));
    assert(back->rgba[3] == 255);
  }
  // The other order of bytes gives the same file.
  auto pixels = picture(64, 48, 0);
  const auto file = jpeg::encode({pixels, 64, 48}, 60);
  for (std::size_t at = 0; at < pixels.size(); at += 4) {
    std::swap(pixels[at], pixels[at + 2]);
  }
  assert(jpeg::encode({pixels, 64, 48, jpeg::Order::Bgra}, 60) == file);
  assert(jpeg::encode({pixels, 64, 48}, 20).size() < jpeg::encode({pixels, 64, 48}, 95).size());
  // The strongest edges, at full quality.
  std::vector<std::uint8_t> hard;
  for (int cell = 0; cell < 32 * 32; ++cell) {
    const auto shade = static_cast<std::uint8_t>((cell + (cell / 32)) % 2 == 0 ? 0 : 255);
    hard.insert(hard.end(), {shade, shade, shade, 255});
  }
  const auto back = jpeg::decode(jpeg::encode({hard, 32, 32}, 100));
  assert(back && difference(hard, back->rgba) < 3);
  assert(jpeg::encode({hard, 64, 64}, 60).empty() && jpeg::encode({hard, 0, 9}, 60).empty());
}

void damage_is_refused() {
  const auto pixels = picture(64, 48, 0);
  const auto file = jpeg::encode({pixels, 64, 48}, 60);
  assert(!jpeg::decode(file, std::size_t{64} * 47));
  for (std::size_t length = 0; length + 2 < file.size(); length += 7) {
    assert(!jpeg::decode({file.data(), length}));
  }
  // Whatever a byte is changed to, the reader stays inside the file; the sanitizers' build sees to
  // it.
  for (std::size_t at = 0; at < file.size(); ++at) {
    auto changed = file;
    changed[at] = static_cast<std::uint8_t>(changed[at] ^ (at % 2 == 0 ? 0xFFU : 0x11U));
    static_cast<void>(jpeg::decode(changed, 1U << 16U));
  }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void hand_in(clip::Recorder &recorder, int shift, double now) {
  const auto pixels = picture(64, 48, shift);
  static_cast<void>(recorder.clip()); // waits for the thread, which a program never does
  assert(recorder.add_picture({pixels, 64, 48}, now));
}

void the_last_seconds_stay() {
  clip::Recorder recorder{{.seconds = 2, .rate = 10, .audio_rate = 1000, .audio_channels = 2}};
  assert(recorder.clip().frames.empty());
  assert(recorder.due(100));
  std::vector<std::int16_t> samples(200);
  for (int step = 0; step < 50; ++step) {
    const double now = 100 + (step / 10.0);
    hand_in(recorder, step, now);
    assert(!recorder.due(now + 0.05) && recorder.due(now + 0.1001));
    std::ranges::fill(samples, static_cast<std::int16_t>(step));
    recorder.add_audio(samples);
  }
  const clip::Clip kept = recorder.clip();
  assert(kept.frames.size() == 20 && kept.width == 64 && kept.height == 48);
  assert(kept.frames.front().at == 0 && std::abs(kept.seconds - 2) < 1e-6);
  assert(kept.audio.size() == 4000 && kept.audio.front() == 30 && kept.audio.back() == 49);
  const auto shown = jpeg::decode(kept.frame_at(0.95)->jpeg);
  assert(shown && difference(shown->rgba, picture(64, 48, 39)) < 12);

  std::string error;
  const auto file = std::filesystem::temp_directory_path() /
                    ("lucent-clip-" + std::to_string(std::rand()) + ".avi");
  assert(clip::write_avi(kept, 10, file, error));
  const auto read = clip::read_avi(file, error);
  assert(read && read->width == 64 && read->height == 48 && read->frames.size() == 20);
  assert(std::abs(read->seconds - 2) < 1e-6 && read->audio == kept.audio);
  assert(read->audio_rate == 1000 && read->audio_channels == 2);
  for (std::size_t at = 0; at < 20; ++at) {
    assert(read->frames[at].jpeg == kept.frames[at].jpeg);
  }
  if (std::getenv("LUCENT_KEEP_CLIP") != nullptr) {
    std::printf("%s\n", file.string().c_str());
  } else {
    std::filesystem::remove(file);
  }
  assert(!clip::read_avi(file.string() + ".none", error) && !error.empty());
  assert(!clip::write_avi({}, 10, file, error));

  // Another size begins again, and so does clear.
  const auto other = picture(32, 32, 0);
  assert(recorder.add_picture({other, 32, 32}, 106));
  assert(recorder.clip().frames.size() == 1 && recorder.clip().width == 32);
  recorder.clear();
  assert(recorder.clip().frames.empty() && recorder.due(0));
}

void the_bytes_are_bounded() {
  clip::Recorder recorder{{.seconds = 60, .rate = 10, .max_bytes = 8000}};
  for (int step = 0; step < 60; ++step) {
    hand_in(recorder, step, step / 10.0);
  }
  const clip::Clip kept = recorder.clip();
  assert(kept.bytes() <= 8000 && kept.frames.size() > 2);
  assert(kept.audio_rate == 0 && kept.audio.empty());
}

} // namespace

int main() {
  pictures_survive();
  damage_is_refused();
  the_last_seconds_stay();
  the_bytes_are_bounded();
  std::puts("pictures survive JPEG, and the last seconds of a program its file");
  return 0;
}
