#include "lucent/log.h"

#include "lucent/config.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#endif
#ifdef _WIN32
#include <share.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace lucent {

// Starts at 1, not 0: a Channel's packed cache word is value-initialised to 0, i.e. "generation 0,
// answer false". Starting the global at 1 makes that initial state unmatchable, so the first read
// of any Channel — including one constructed and read during static initialisation, before the
// environment has ever been consulted — necessarily misses and resolves properly. A 0 start would
// have made an early-constructed handle report a confident false forever.
namespace {

// CONSTRUCTED ON FIRST USE AND NEVER DESTROYED — see the identical note in config.cpp. Ordinary
// namespace-scope State objects were subject to static-initialisation order across translation
// units, so a consumer logging from its own static initialiser could reach an unconstructed
// container. The constant-initialized once flag/pointer preserve first-use construction without
// destruction. A logger must work from the program's first line to its last.
struct State {
  std::mutex mutex;
  Sink sink;                 // empty -> default file/stderr sink
  std::FILE *file = nullptr; // the log file, opened on first use
  bool file_resolved = false;
  std::uint64_t file_bytes = 0;             // the open file's size, for LogOutputs::max_bytes
  LogOutputs outputs;                       // the program's choice; LUCENT_LOG_FILE overrides it
  std::unordered_set<std::string> channels; // explicitly enabled channels
  bool all_channels = false;
  bool channels_loaded = false;
  // True once enable_channels()/enable_channel() has been called. Code that names its channels
  // outranks the environment, so a later re-arm must not throw that away.
  bool channels_explicit = false;
};

constinit std::once_flag state_once;
constinit State *state_storage = nullptr;

State &state() {
  std::call_once(state_once, [] {
    state_storage = new State();
  });
  return *state_storage;
}

// FAST PATH FOR THE OVERWHELMINGLY COMMON CASE: no channels enabled at all.
//
// channel_enabled() is called at EVERY debug() site, whether or not the channel is on, and it took
// the mutex and constructed a std::string from the string_view before it could answer "no". A
// consuming port measured it at 6.06% of total CPU with logging entirely switched OFF — an
// unconditional cost paid by every caller for the privilege of not logging. That is the wrong shape
// for a library whose whole premise is that a disabled channel is free.
//
// `g_any_enabled` is false whenever the channel set is loaded and empty. It is written only under
// the state mutex and read without it, which is safe here: the read is a single relaxed atomic
// load, and a reader that races a concurrent enable_channels() simply gets the old answer for one
// call — the same outcome it would get by acquiring the lock a moment earlier. Nothing is torn.
//
// It starts FALSE-with-unloaded so the first call still takes the slow path, loads the environment
// and sets it correctly; a bare `false` default would have permanently disabled logging.
std::atomic<bool> g_any_enabled{false};
std::atomic<bool> g_loaded{false};

// THE ENABLED SET, READABLE WITHOUT THE MUTEX — the other half of the fast path above.
//
// `g_any_enabled` made a channel free only while NOTHING was enabled. The moment a consumer turned
// one channel on — which is what anybody debugging or profiling does — every string-keyed call site
// went back to the full slow path: lock the mutex, construct a std::string from the string_view,
// hash it. MEASURED on the Tomba!2 port: enabling a channel that NOTHING logs to (`nosuchchannel`,
// a pure negative control, so zero actual debug work) cost +6.4% of total run time, and the
// in-tree bench below put one string-keyed gate at 18.9 ns against the Channel handle's 0.65 ns.
// So the earlier "a disabled channel is free" fix was true only for the all-off case, and the
// cost it removed came straight back for exactly the runs that measure anything.
//
// The set is READ constantly and WRITTEN almost never (an enable_channels() call or two per
// process), and it holds a handful of short names. That is the shape of an immutable snapshot
// published behind an atomic pointer: readers take no lock, allocate nothing and hash nothing, and
// a lookup is a linear scan of a few string compares that reject on length first.
//
// NEVER FREED, deliberately. Replacing a snapshot leaves the old one alive, so a reader that loaded
// the pointer a moment before a concurrent enable_channels() keeps reading a valid object instead
// of one being destroyed under it — the alternative is reference counting or hazard pointers on the
// hottest read in the library. The leak is bounded by the number of enable calls a process makes
// (a handful), each a few dozen bytes, and it matches this file's existing never-destroyed policy
// for State itself.
struct ChannelSnapshot {
  bool all = false;
  std::vector<std::string> names;
};
std::atomic<const ChannelSnapshot *> g_snapshot{nullptr};

// Publish the current set as a new immutable snapshot. MUST be called under state().mutex, and is
// called from exactly one place (refresh_any_enabled_locked) so no mutation can forget to.
void publish_snapshot_locked() {
  auto *snap = new ChannelSnapshot();
  snap->all = state().all_channels;
  snap->names.assign(state().channels.begin(), state().channels.end());
  // Release: everything written into *snap must be visible to a reader that acquires this pointer.
  g_snapshot.store(snap, std::memory_order_release);
}

// The lock-free answer. A null snapshot means nothing has ever been loaded, which cannot mean
// "enabled" — the callers below load first, so this returns false only when the set is genuinely
// unknown-and-empty.
bool enabled_in_snapshot(std::string_view channel) {
  const ChannelSnapshot *snap = g_snapshot.load(std::memory_order_acquire);
  if (!snap) {
    return false;
  }
  if (snap->all) {
    return true;
  }
  for (const std::string &name : snap->names) {
    if (name == channel) {
      return true;
    }
  }
  return false;
}

// Recompute the fast-path flag. MUST be called under state().mutex by anything that changes the
// set.
//
// Also bumps the generation every Channel handle stamps itself against. Anything that can change
// what a channel resolves to comes through here, which is what makes "invalidate every cached
// handle in the program" a single store. Same relaxed-under-the-mutex reasoning as above: a reader
// racing an enable_channels() gets the old answer for one call, then re-resolves.
void refresh_any_enabled_locked() {
  g_any_enabled.store(state().all_channels || !state().channels.empty(), std::memory_order_relaxed);
  g_loaded.store(state().channels_loaded, std::memory_order_relaxed);
  publish_snapshot_locked();
  detail::g_channel_generation.store(
      detail::g_channel_generation.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

// Answer for one name, with the set already loaded. Caller holds state().mutex.
bool channel_enabled_locked(std::string_view channel) {
  // Reads the SAME snapshot the lock-free path does, rather than a second structure that has to be
  // kept in agreement with it. The mutex is already held by the caller, and the snapshot is
  // republished under it by every mutation, so what this sees is current by construction.
  return enabled_in_snapshot(channel);
}

std::FILE *open_append_file(const std::string &path) {
#ifdef _WIN32
  // fopen_s denies other programs the file; a log is read while it is written.
  return _fsopen(path.c_str(), "a", _SH_DENYNO);
#else
  return std::fopen(path.c_str(), "a");
#endif
}

#ifndef __ANDROID__
// A Windows GUI program's stderr has no handle behind it (its descriptor is -2); a macOS app
// opened from Finder gets /dev/null from launchd. Android logs to logcat instead.
bool has_stderr() {
#ifdef _WIN32
  return _fileno(stderr) >= 0;
#else
  struct stat own = {};
  if (fstat(STDERR_FILENO, &own) != 0) {
    return false;
  }
  struct stat null = {};
  return !(S_ISCHR(own.st_mode) && stat("/dev/null", &null) == 0 && own.st_rdev == null.st_rdev);
#endif
}
#endif

// "cd, gpu" or "all"; spaces around a name are ignored. Caller holds state().mutex.
void add_channel_list_locked(std::string_view list) {
  while (true) {
    const std::size_t comma = list.find(',');
    std::string_view name(list.data(), comma == std::string_view::npos ? list.size() : comma);
    while (!name.empty() && name.front() == ' ') {
      name.remove_prefix(1);
    }
    while (!name.empty() && name.back() == ' ') {
      name.remove_suffix(1);
    }
    if (name == "all") {
      state().all_channels = true;
    } else if (!name.empty()) {
      state().channels.emplace(name);
    }
    if (comma == std::string_view::npos) {
      return;
    }
    list.remove_prefix(comma + 1);
  }
}

void load_channels_locked() {
  if (state().channels_loaded) {
    return;
  }
  state().channels_loaded = true;
  // NOT config::text("LUCENT_DEBUG"): which variable this is comes from config, so that a consumer
  // can name it (PSXPORT_DEBUG) at build time and this lazy first-use load already reads the right
  // one — with no initialisation call for anything to run before.
  const std::string &list = config::channel_list();
  if (list.empty()) {
    // THE CASE THE FAST PATH EXISTS FOR, and the one this early return originally skipped: no
    // channels configured. Without refreshing here, g_loaded stayed false, the lock-free path never
    // engaged, and the optimisation measured as having no effect at all — correct-looking code that
    // did nothing. Set the flags before returning.
    refresh_any_enabled_locked();
    return;
  }
  add_channel_list_locked(list);
  refresh_any_enabled_locked();
}

// Whether the program's file is bounded and has reached its bound. Caller holds state().mutex.
bool file_full_locked() {
  const std::uint64_t bound = state().outputs.max_bytes;
  return bound > 0 && config::log_file_path().empty() && state().file_bytes >= bound;
}

// Moves the program's full file to `<file>.1` and starts it again. Caller holds state().mutex.
void rotate_file_locked() {
  if (state().file != nullptr) {
    std::fclose(state().file);
  }
  const std::filesystem::path path{state().outputs.file};
  std::filesystem::path kept = path;
  kept += ".1";
  std::error_code error;
  std::filesystem::rename(path, kept, error);
  state().file = open_append_file(state().outputs.file);
  state().file_bytes = 0;
}

// LUCENT_LOG_FILE, else the program's file; null when neither is named or it cannot be opened.
std::FILE *file_locked() {
  if (!state().file_resolved) {
    state().file_resolved = true;
    const std::string &named = config::log_file_path();
    const std::string &path = named.empty() ? state().outputs.file : named;
    state().file = path.empty() ? nullptr : open_append_file(path);
    std::error_code error;
    const std::uintmax_t size = path.empty() ? 0 : std::filesystem::file_size(path, error);
    state().file_bytes = error ? 0 : size;
    if (state().file != nullptr && file_full_locked()) {
      rotate_file_locked();
    }
  }
  return state().file;
}

void write_line(std::FILE *out, std::string_view line) {
  std::fwrite(line.data(), 1, line.size(), out);
  std::fputc('\n', out);
  // Flushed per line so `tail -f` shows progress and a crash does not swallow the last lines. Not
  // setvbuf(_IOLBF): the Windows CRT has no line buffering and rejects a zero size as invalid.
  std::fflush(out);
}

#if defined(__ANDROID__)
// Android throws away an app's stdout and stderr unless a system property redirects them, so the
// default stream sink is silent on a device. logcat is the platform's log and it wants the pieces
// rather than one formatted line: a priority it can filter on and a tag it can group by. An
// installed sink and LUCENT_LOG_FILE still win -- those are explicit choices -- so this is the
// default path only.
int android_priority(Level level) {
  switch (level) {
  case Level::Debug:
    return ANDROID_LOG_DEBUG;
  case Level::Warn:
    return ANDROID_LOG_WARN;
  case Level::Error:
    return ANDROID_LOG_ERROR;
  default:
    return ANDROID_LOG_INFO;
  }
}
#endif

// Warnings and errors suffix the channel so they stay greppable without a separate stream or an
// extra column: "[cd] ok" / "[cd:warn] odd" / "[cd:error] failed".
std::string tag_for(Level level, std::string_view channel) {
  switch (level) {
  case Level::Warn:
    return std::string(channel) + ":warn";
  case Level::Error:
    return std::string(channel) + ":error";
  default:
    return std::string(channel);
  }
}

// UTC is deliberate: logs from machines in different time zones remain directly comparable, and
// the trailing Z makes that contract explicit rather than leaving an unlabeled local time. Keep
// the formatter here, at the single sink boundary, so stderr, files, and installed sinks cannot
// drift into different timestamp schemes.
std::string timestamp_now() {
  auto now = std::chrono::system_clock::now();
  auto since_epoch = now.time_since_epoch();
  auto seconds = std::chrono::duration_cast<std::chrono::seconds>(since_epoch);
  auto milliseconds =
      std::chrono::duration_cast<std::chrono::milliseconds>(since_epoch - seconds).count();
  std::time_t epoch_seconds = std::chrono::system_clock::to_time_t(now);
  std::tm utc{};
#ifdef _WIN32
  gmtime_s(&utc, &epoch_seconds);
#else
  gmtime_r(&epoch_seconds, &utc);
#endif

  char text[] = "[0000-00-00T00:00:00.000Z] ";
  auto write_two_digits = [&text](std::size_t offset, int value) {
    text[offset] = static_cast<char>('0' + value / 10 % 10);
    text[offset + 1] = static_cast<char>('0' + value % 10);
  };
  int year = utc.tm_year + 1900;
  text[1] = static_cast<char>('0' + year / 1000 % 10);
  text[2] = static_cast<char>('0' + year / 100 % 10);
  write_two_digits(3, year);
  write_two_digits(6, utc.tm_mon + 1);
  write_two_digits(9, utc.tm_mday);
  write_two_digits(12, utc.tm_hour);
  write_two_digits(15, utc.tm_min);
  write_two_digits(18, utc.tm_sec);
  write_two_digits(21, static_cast<int>(milliseconds / 10));
  text[23] = static_cast<char>('0' + milliseconds % 10);
  return text;
}

// A sink that throws ends the process, as the log() contract says.
// NOLINTNEXTLINE(bugprone-exception-escape): never given an empty sink, so no bad_function_call
void deliver_to_sink(const Sink &sink, Level level, std::string_view line) noexcept {
  sink(level, line);
}

} // namespace

void log(Level level, std::string_view channel, std::string_view message) noexcept {
  // Leading newlines are blank-line separators a caller uses to set a banner apart. Emit them
  // before the prefix, otherwise the tag ends up stranded on the line above its own message.
  std::size_t lead = 0;
  while (lead < message.size() && message[lead] == '\n') {
    ++lead;
  }
  std::string_view body = message;
  body.remove_prefix(lead);

  std::string line;
  line.reserve(body.size() + channel.size() + 36);
  line.append(lead, '\n');
  line.append(timestamp_now());
  line.push_back('[');
  line.append(tag_for(level, channel));
  line.append("] ");
  line.append(body);

  std::lock_guard lock(state().mutex);
  if (state().sink) {
    deliver_to_sink(state().sink, level, line);
    return;
  }
  std::FILE *file = file_locked();
  if (file != nullptr) {
    write_line(file, line);
    state().file_bytes += line.size() + 1;
    if (file_full_locked()) {
      rotate_file_locked();
    }
  }
  if (file != nullptr && (!config::log_file_path().empty() || !state().outputs.console)) {
    return;
  }
#if defined(__ANDROID__)
  // logcat stamps and tags the entry itself, so it gets the body, not the composed line.
  __android_log_write(android_priority(level), std::string(channel).c_str(),
                      std::string(body).c_str());
#else
  if (file == nullptr || has_stderr()) {
    write_line(stderr, line);
  }
#endif
}

namespace detail {
bool channel_enabled(std::string_view channel) {
  // No lock, no allocation, no hash: once the set is known to be empty, nothing can be enabled.
  if (g_loaded.load(std::memory_order_relaxed) && !g_any_enabled.load(std::memory_order_relaxed)) {
    return false;
  }
  // Channels ARE enabled, and this one may not be. Still no lock and no allocation: the snapshot
  // answers it. This is the path that used to cost 18.9 ns and 6.4% of a profiling run.
  if (g_loaded.load(std::memory_order_relaxed)) {
    return enabled_in_snapshot(channel);
  }
  // First call only: nothing has read the environment yet. Load it, which publishes a snapshot, and
  // then answer from that snapshot like everyone else.
  {
    std::lock_guard lock(state().mutex);
    load_channels_locked();
  }
  return enabled_in_snapshot(channel);
}

void rearm_channels_from_env() {
  std::lock_guard lock(state().mutex);
  if (state().channels_explicit) {
    return; // an explicit enable_channels() outranks the environment
  }
  if (!state().channels_loaded) {
    return; // nothing loaded yet; the next call reads the new name
  }
  state().channels.clear();
  state().all_channels = false;
  state().channels_loaded = false;
  refresh_any_enabled_locked(); // g_loaded goes false: the fast path re-consults on the
                                // next call, and every Channel handle re-resolves
}
} // namespace detail

bool Channel::resolve() const {
  std::uint64_t gen;
  bool on;
  {
    std::lock_guard lock(state().mutex);
    load_channels_locked();
    on = channel_enabled_locked(name_);
    // Read the generation INSIDE the lock, and after load_channels_locked() — which may itself have
    // bumped it. Stamping with a value read before the lock would label a fresh answer with a
    // superseded generation (harmless) or, worse, label it with one that a concurrent
    // enable_channels() is about to reuse. Under the lock the pair is consistent by construction:
    // if the set changes after we unlock, the generation is already past ours and the next read
    // misses.
    gen = detail::g_channel_generation.load(std::memory_order_relaxed);
  }
  state_.store((gen << 1U) | static_cast<std::uint64_t>(on), std::memory_order_relaxed);
  return on;
}

bool channel_on(std::string_view channel) {
  return detail::channel_enabled(channel);
}

void enable_channels(std::string_view list) {
  std::lock_guard lock(state().mutex);
  state().channels.clear();
  state().all_channels = false;
  state().channels_loaded = true;   // an explicit call wins over the environment
  state().channels_explicit = true; // ...and keeps winning across a later re-arm
  add_channel_list_locked(list);
  refresh_any_enabled_locked();
}

void enable_channel(std::string_view channel, bool on) {
  std::lock_guard lock(state().mutex);
  load_channels_locked();
  state().channels_explicit = true;
  std::string key(channel);
  if (on) {
    state().channels.insert(key);
  } else {
    state().channels.erase(key);
  }
  refresh_any_enabled_locked();
}

void set_sink(Sink sink) {
  std::lock_guard lock(state().mutex);
  state().sink = std::move(sink);
}

void set_log_outputs(LogOutputs outputs) {
  std::lock_guard lock(state().mutex);
  state().outputs = std::move(outputs);
  if (!config::log_file_path().empty()) {
    return;
  }
  if (state().file != nullptr) {
    std::fclose(state().file);
  }
  // Opened again on the next line.
  state().file = nullptr;
  state().file_resolved = false;
}

void Line::append(std::string_view piece) {
  if (truncated_) {
    return;
  }
  if (text_.size() + piece.size() > kMaxLength) {
    text_.append(piece.substr(0, kMaxLength - text_.size()));
    text_.append("...");
    truncated_ = true;
    return;
  }
  text_.append(piece);
}

void Line::flush(Level level, std::string_view channel) {
  if (text_.empty()) {
    return;
  }
  log(level, channel, text_);
  clear();
}

void Line::flush_debug(std::string_view channel) {
  if (text_.empty()) {
    return;
  }
  if (detail::channel_enabled(channel)) {
    log(Level::Debug, channel, text_);
  }
  clear();
}

void Line::flush_debug(const Channel &channel) {
  if (text_.empty()) {
    return;
  }
  if (channel.enabled()) {
    log(Level::Debug, channel.name(), text_);
  }
  clear();
}

} // namespace lucent
