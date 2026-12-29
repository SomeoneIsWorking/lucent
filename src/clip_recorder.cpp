#include "lucent/clip_recorder.h"

#include "lucent/worker.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace lucent::clip {

struct Recorder::State {
  explicit State(RecorderOptions given) : options{given} {
    options.rate = std::max(options.rate, 1);
    options.seconds = std::max(options.seconds, 1.0 / options.rate);
    options.audio_rate = std::max(options.audio_rate, 0);
    options.audio_channels = std::clamp(options.audio_channels, 1, 8);
    audio.resize(static_cast<std::size_t>(options.seconds * options.audio_rate) *
                 static_cast<std::size_t>(options.audio_channels));
  }

  // The picture the thread has to do.
  struct Waiting {
    std::vector<std::uint8_t> pixels;
    int width = 0;
    int height = 0;
    jpeg::Order order = jpeg::Order::Rgba;
    double at = 0;
  };

  RecorderOptions options;
  // Of the thread that hands pictures in.
  double next = -std::numeric_limits<double>::infinity();

  std::mutex mutex;
  std::condition_variable changed;
  bool stopping = false;
  bool full = false; // `waiting` holds a picture, or the thread is at it
  bool taken = false;
  unsigned generation = 0; // raised by clear(), so that a picture begun before it is dropped
  Waiting waiting;
  int width = 0;
  int height = 0;
  std::deque<Frame> frames; // `at` in the caller's seconds
  std::size_t bytes = 0;

  std::mutex audio_mutex;
  std::vector<std::int16_t> audio; // a ring
  std::size_t audio_next = 0;
  std::size_t audio_count = 0;

  // Last, so that it ends before what it uses.
  Worker worker;

  void run();
  void forget();
  void trim();
};

void Recorder::State::forget() {
  frames.clear();
  bytes = 0;
}

void Recorder::State::trim() {
  const std::size_t sound = audio.size() * sizeof(std::int16_t);
  const std::size_t room = options.max_bytes > sound ? options.max_bytes - sound : 0;
  while (frames.size() > 1 &&
         (bytes > room || frames.back().at - frames.front().at >= options.seconds)) {
    bytes -= frames.front().jpeg.size();
    frames.pop_front();
  }
}

void Recorder::State::run() {
  Waiting mine;
  std::unique_lock lock{mutex};
  while (true) {
    changed.wait(lock, [this] {
      return stopping || (full && !taken);
    });
    if (stopping) {
      return;
    }
    taken = true;
    std::swap(mine, waiting);
    const unsigned begun = generation;
    lock.unlock();
    auto made = jpeg::encode({mine.pixels, mine.width, mine.height, mine.order}, options.quality);
    lock.lock();
    if (begun == generation && !made.empty()) {
      if (mine.width != width || mine.height != height) {
        forget();
        width = mine.width;
        height = mine.height;
      }
      bytes += made.size();
      frames.push_back({mine.at, std::move(made)});
      trim();
    }
    std::swap(mine, waiting); // its memory is used again
    full = false;
    taken = false;
    changed.notify_all();
  }
}

Recorder::Recorder(RecorderOptions options) : state_{std::make_unique<State>(options)} {
  state_->worker = Worker{[state = state_.get()](const StopToken &) {
    state->run();
  }};
}

Recorder::~Recorder() {
  {
    const std::lock_guard lock{state_->mutex};
    state_->stopping = true;
  }
  state_->changed.notify_all();
}

bool Recorder::due(double now) const {
  return now >= state_->next;
}

bool Recorder::add_picture(const jpeg::Pixels &pixels, double now) {
  const std::size_t size = static_cast<std::size_t>(std::max(pixels.width, 0)) *
                           static_cast<std::size_t>(std::max(pixels.height, 0)) * 4;
  if (size == 0 || pixels.bytes.size() < size) {
    return false;
  }
  const double step = 1.0 / state_->options.rate;
  // In step with the rate, but after a pause from now on.
  state_->next = now - state_->next < step ? state_->next + step : now + step;
  {
    const std::lock_guard lock{state_->mutex};
    if (state_->full) {
      return false;
    }
    State::Waiting &waiting = state_->waiting;
    waiting.pixels.assign(pixels.bytes.begin(),
                          pixels.bytes.begin() + static_cast<std::ptrdiff_t>(size));
    waiting.width = pixels.width;
    waiting.height = pixels.height;
    waiting.order = pixels.order;
    waiting.at = now;
    state_->full = true;
  }
  state_->changed.notify_all();
  return true;
}

void Recorder::add_audio(std::span<const std::int16_t> samples) {
  const std::lock_guard lock{state_->audio_mutex};
  std::vector<std::int16_t> &ring = state_->audio;
  if (ring.empty()) {
    return;
  }
  if (samples.size() > ring.size()) {
    samples = samples.last(ring.size());
  }
  const std::size_t before_end = std::min(samples.size(), ring.size() - state_->audio_next);
  std::ranges::copy(samples.first(before_end),
                    ring.begin() + static_cast<std::ptrdiff_t>(state_->audio_next));
  std::ranges::copy(samples.subspan(before_end), ring.begin());
  state_->audio_next = (state_->audio_next + samples.size()) % ring.size();
  state_->audio_count = std::min(state_->audio_count + samples.size(), ring.size());
}

Clip Recorder::clip() const {
  Clip kept;
  {
    std::unique_lock lock{state_->mutex};
    state_->changed.wait(lock, [this] {
      return !state_->full;
    });
    if (state_->frames.empty()) {
      return kept;
    }
    kept.width = state_->width;
    kept.height = state_->height;
    kept.frames.assign(state_->frames.begin(), state_->frames.end());
  }
  const double first = kept.frames.front().at;
  for (Frame &frame : kept.frames) {
    frame.at -= first;
  }
  kept.seconds = kept.frames.back().at + (1.0 / state_->options.rate);

  const std::lock_guard lock{state_->audio_mutex};
  const std::vector<std::int16_t> &ring = state_->audio;
  if (ring.empty() || state_->audio_count == 0) {
    return kept;
  }
  const auto channels = static_cast<std::size_t>(state_->options.audio_channels);
  kept.audio_rate = state_->options.audio_rate;
  kept.audio_channels = state_->options.audio_channels;
  // Both end now, so what the sound has less than the pictures is silence before it.
  const std::size_t wanted =
      static_cast<std::size_t>(std::llround(kept.seconds * kept.audio_rate)) * channels;
  const std::size_t taken = std::min(state_->audio_count, wanted);
  kept.audio.assign(wanted, 0);
  const std::size_t from = (state_->audio_next + ring.size() - taken) % ring.size();
  for (std::size_t index = 0; index < taken; ++index) {
    kept.audio[wanted - taken + index] = ring[(from + index) % ring.size()];
  }
  return kept;
}

void Recorder::clear() {
  {
    const std::lock_guard lock{state_->mutex};
    ++state_->generation;
    state_->forget();
  }
  state_->next = -std::numeric_limits<double>::infinity();
  const std::lock_guard lock{state_->audio_mutex};
  state_->audio_next = 0;
  state_->audio_count = 0;
}

} // namespace lucent::clip
