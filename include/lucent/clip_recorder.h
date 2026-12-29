// lucent/clip_recorder.h — keeps the last seconds of a running program (lucent/clip.h), cheaply
// enough to stay on while a player plays. The program draws its picture small, reads it back and
// hands it in; a thread of the recorder's own makes the JPEG. Nothing touches the disk. A program
// that is slow, or one whose pictures come faster than the thread takes them, loses pictures and
// never waits.
#pragma once

#include "lucent/clip.h"
#include "lucent/jpeg.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace lucent::clip {

struct RecorderOptions {
  double seconds = 15;
  int rate = 15; // pictures a second
  int quality = 60;
  std::size_t max_bytes = std::size_t{4} << 20U; // of pictures and sound; the oldest go first
  int audio_rate = 0;                            // 0 records no sound
  int audio_channels = 2;
};

class Recorder {
public:
  explicit Recorder(RecorderOptions options);
  ~Recorder();
  Recorder(const Recorder &) = delete;
  Recorder &operator=(const Recorder &) = delete;
  Recorder(Recorder &&) = delete;
  Recorder &operator=(Recorder &&) = delete;

  // Whether a picture is due at `now`, in seconds of a clock that only goes on; ask before drawing
  // one. One thread owns `due`, `add_picture` and `clear`.
  [[nodiscard]] bool due(double now) const;
  // Copies the picture and returns. `now` is when it was shown, which may lie some frames back.
  // False when the thread is still at the one before. A new size begins the recording again.
  bool add_picture(const jpeg::Pixels &pixels, double now);
  // Interleaved samples as they are played; any one thread, the sound's own included.
  void add_audio(std::span<const std::int16_t> samples);

  // What is kept now, the last picture handed in included. The recording goes on.
  [[nodiscard]] Clip clip() const;
  void clear();

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace lucent::clip
