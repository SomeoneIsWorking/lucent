// lucent/log.h — one logger, four levels, named channels.
//
//     lucent::info ("boot", "loaded {} ({} bytes)", path, size);
//     lucent::warn ("cd",   "{} missing — extracting from disc", path);
//     lucent::error("boot", "cannot resolve {}", path);
//     lucent::debug("gpu",  "prim {} at ({}, {})", i, x, y);   // only when the channel is on
//
// Output is `[YYYY-MM-DDTHH:MM:SS.mmmZ] [channel] message`, one UTC-timestamped line per call — the
// newline is added for you, and message text should not contain the channel name or a trailing
// newline.
//
// THE RULE THIS HEADER EXISTS TO ENFORCE: pick by AUDIENCE, not by taste.
//   * Something a normal run should print  -> info / warn / error. Always emitted.
//   * Something shown only when asked for  -> debug("channel", ...). Off unless enabled.
// Anything else — a bare printf, a std::cout, a `if (verbose) fprintf(...)` two-step — bypasses the
// sink, so it escapes log-to-file, escapes capture in tests, and cannot be turned off.
//
// Channels are enabled from the environment: LUCENT_DEBUG=cd,gpu  (or LUCENT_DEBUG=all). The
// variable respects lucent::config's prefix, so an app with prefix "MYAPP_" reads
// MYAPP_LUCENT_DEBUG. Output goes to stderr unless LUCENT_LOG_FILE names a file, or a sink is
// installed in code.
//
// COST — measured, not asserted (see test_channel_gate_is_measurably_cheaper in tests/):
//   * With NO channel enabled at all, debug("chan", ...) is one relaxed atomic load and a branch.
//     That is the usual case, and it is genuinely free.
//   * With ANY channel enabled — i.e. exactly when someone is debugging — the string_view form has
//     to hash the name, so it takes the mutex and builds a std::string. It is NOT one bool test.
//   * On a hot path, keep a `lucent::Channel` in the owning object or another scope whose lifetime
//     covers its callers (below).
//
//   Measured, gcc 15 -O3, x86-64, single-threaded, 2M iterations, one channel ON and the measured
//   channel OFF (the case that hurts), median of five runs:
//
//       channel_on("otattr")            19.4 ns/call        debug("otattr", ...)   18.3 ns/call
//       Channel gate  `if (ch)`          0.67 ns/call       debug(ch, ...)          0.66 ns/call
//                                       ~29x cheaper                               ~28x cheaper
//
//   That mutex is uncontended in this benchmark, so 29x is the FLOOR: with several threads logging,
//   the string_view path degrades and the Channel path does not (it never takes the lock).
#pragma once

#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

// Raw log(), sinks, channels, and Line do not need the C++20 formatting library. GCC 11's
// libstdc++ has no <format>, and a consumer using only those core APIs must still compile. The
// convenience templates remain available wherever the standard library actually provides them.
#if !defined(LUCENT_DISABLE_STD_FORMAT) && defined(__has_include)
#if __has_include(<format>)
#include <format>
#if defined(__cpp_lib_format)
#define LUCENT_HAS_STD_FORMAT 1
// libc++ has shipped a working std::format since LLVM 17, but withholds
// __cpp_lib_format until every <chrono> and <ranges> formatter is finished.
// Measured: the NDK 28 sysroot (libc++ 19) advertises only
// __cpp_lib_format_uchar, yet compiles std::format over strings, integers and
// floating point -- which is all Lucent asks of it. Ask the library, not the
// macro it is still holding back, or every libc++ consumer silently loses the
// formatted API and fails at the call site with "no member named 'info'".
#elif defined(_LIBCPP_VERSION) && _LIBCPP_VERSION >= 170000
#define LUCENT_HAS_STD_FORMAT 1
#endif
#endif
#endif
#ifndef LUCENT_HAS_STD_FORMAT
#define LUCENT_HAS_STD_FORMAT 0
#endif

#if !LUCENT_HAS_STD_FORMAT && defined(LUCENT_USE_FMT)
#include <fmt/format.h>
#define LUCENT_HAS_FORMAT 1
#elif LUCENT_HAS_STD_FORMAT
#define LUCENT_HAS_FORMAT 1
#else
#define LUCENT_HAS_FORMAT 0
#endif

namespace lucent {

// Preserve the public log-level ABI across existing binary consumers.
// NOLINTNEXTLINE(performance-enum-size)
enum class Level { Debug, Info, Warn, Error };

// ── Channel: a name resolved once, for hot call sites ───────────────────────────────────────────
// The string_view helpers below hash the channel name on every call. That is fine for the ordinary
// call site and wrong for one that runs per guest instruction, per packet, per pixel. A Channel
// resolves the name once and caches the answer next to a stamp of the enabled-channel set, so the
// steady-state gate is a load, a compare and a branch:
//
//     lucent::Channel channel_{"otattr"};  // member of the owning class
//     if (ch) { ...work you only do when diagnosing... }
//     lucent::debug(ch, "store {:08X}", addr);
//
// It is NOT a stale snapshot: every enable_channels() / enable_channel() bumps a global generation,
// which invalidates every Channel in the program at once, so a REPL `debug gpu` typed mid-run takes
// effect on the next call. A Channel built (and even read) before the environment has been loaded
// is handled — it simply misses once more.
//
// The name is borrowed, not copied: pass a string literal or something that outlives the Channel.
namespace detail {
// Bumped under the log mutex whenever the enabled set changes; read without the mutex. Constant
// initialization keeps the early-static-init fast path valid without a separate extern definition.
inline constinit std::atomic<std::uint64_t> g_channel_generation{1};
} // namespace detail

class Channel {
public:
  constexpr explicit Channel(std::string_view name) : name_(name) {
  }
  Channel(const Channel &) = delete;
  Channel &operator=(const Channel &) = delete;

  constexpr std::string_view name() const {
    return name_;
  }

  // True while this channel is emitting. One relaxed load of the global generation, one relaxed
  // load of the cached word, one compare.
  explicit operator bool() const {
    return enabled();
  }
  bool enabled() const {
    std::uint64_t gen = detail::g_channel_generation.load(std::memory_order_relaxed);
    std::uint64_t cached = state_.load(std::memory_order_relaxed);
    if ((cached >> 1U) == gen) {
      return (cached & 1u) != 0;
    }
    return resolve();
  }

private:
  // Cold: takes the mutex, resolves the name, re-stamps. Out of line so the hot path stays tiny.
  bool resolve() const;

  std::string_view name_;
  // Generation stamp and answer packed into ONE word, deliberately. Two separate atomics could be
  // read half-updated — a reader seeing the new stamp beside the old answer would cache a wrong
  // value and, since the stamp now matches, never look again. That is a permanent wrong answer, not
  // the one-call staleness the rest of this file tolerates. A single relaxed word cannot tear.
  // Starts at 0 (generation 0, answer false) while the global generation starts at 1, so the very
  // first read always misses and goes to resolve(), whatever ran before it.
  mutable std::atomic<std::uint64_t> state_{0};
};

// ── Emitting ────────────────────────────────────────────────────────────────────────────────────
// The formatting entry point. Prefer the level helpers below; this exists for code that computes a
// level at runtime. A log call never throws: a sink or an allocation that fails ends the
// process.
void log(Level level, std::string_view channel, std::string_view message) noexcept;

#if LUCENT_HAS_FORMAT
namespace detail {
#if LUCENT_HAS_STD_FORMAT
template <class... Args> using FormatString = std::format_string<Args...>;
template <class... Args> std::string format(FormatString<Args...> fmt, Args &&...args) {
  return std::format(fmt, std::forward<Args>(args)...);
}
#else
template <class... Args> using FormatString = fmt::format_string<Args...>;
template <class... Args> std::string format(FormatString<Args...> fmt, Args &&...args) {
  return fmt::format(fmt, std::forward<Args>(args)...);
}
#endif

// What a level helper emits: a formatter that throws is reported in the line, never to the caller.
// A consumer built without exceptions has nothing to catch.
template <class... Args> std::string message(FormatString<Args...> fmt, Args &&...args) {
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
  try {
    return detail::format(fmt, std::forward<Args>(args)...);
  } catch (const std::exception &failure) { // format_error, or a locale facet's bad_cast
    // fmt's format string views as fmt::string_view, which std::string cannot be built from
    // directly.
    const auto text = fmt.get();
    return std::string("format failed (") + failure.what() +
           "): " + std::string(text.data(), text.size());
  }
#else
  return detail::format(fmt, std::forward<Args>(args)...);
#endif
}
} // namespace detail

// Format a message WITHOUT emitting it — the same std::format semantics as the level helpers, for
// the caller that composes fragments conditionally (a line whose middle exists only when a field is
// meaningful) and then hands the whole thing to log()/info(). Returning the string keeps those call
// sites inside lucent's formatting dialect instead of reaching for snprintf alongside it.
template <class... Args> std::string format(detail::FormatString<Args...> fmt, Args &&...args) {
  return detail::format(fmt, std::forward<Args>(args)...);
}
#endif

namespace detail {
// The gate behind debug(). Free when no channel is enabled anywhere; a hashed lookup under a mutex
// once any channel is on — see the COST note at the top, and use a Channel on a hot path. Kept out
// of the public surface so the helpers below read cleanly.
bool channel_enabled(std::string_view channel);

// Discard an environment-derived channel set so the next call re-reads it. Called by config when
// something changes WHICH variable, or which name, the set would come from (set_prefix,
// set_channel_env, reset_cache). A set installed by an explicit enable_channels()/enable_channel()
// is left alone — code that named its channels outranks the environment. Also bumps the generation,
// so every Channel handle re-resolves.
void rearm_channels_from_env();
} // namespace detail

#if LUCENT_HAS_FORMAT
template <class... Args>
void info(std::string_view channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  log(Level::Info, channel, detail::message(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void warn(std::string_view channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  log(Level::Warn, channel, detail::message(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void error(std::string_view channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  log(Level::Error, channel, detail::message(fmt, std::forward<Args>(args)...));
}
// Channel-gated. The format arguments are NOT evaluated when the channel is off.
template <class... Args>
void debug(std::string_view channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  if (!detail::channel_enabled(channel)) {
    return;
  }
  log(Level::Debug, channel, detail::message(fmt, std::forward<Args>(args)...));
}

// The same four, taking a resolved Channel. Identical output; the debug() one gates on the cached
// word instead of hashing the name. Migrating a call site is a matter of hoisting the literal.
template <class... Args>
void info(const Channel &channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  log(Level::Info, channel.name(), detail::message(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void warn(const Channel &channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  log(Level::Warn, channel.name(), detail::message(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void error(const Channel &channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  log(Level::Error, channel.name(), detail::message(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void debug(const Channel &channel, detail::FormatString<Args...> fmt, Args &&...args) noexcept {
  if (!channel.enabled()) {
    return;
  }
  log(Level::Debug, channel.name(), detail::message(fmt, std::forward<Args>(args)...));
}
#endif

// ── Channels ────────────────────────────────────────────────────────────────────────────────────
// Usually driven by LUCENT_DEBUG. Call these to change it at runtime — e.g. from a debug console.
bool channel_on(std::string_view channel);   // is this channel currently emitting?
                                             // (a Channel answers the same, far cheaper)
void enable_channels(std::string_view list); // "cd,gpu" or "all"; replaces the current set
void enable_channel(std::string_view channel, bool on = true);

// ── Where output goes ───────────────────────────────────────────────────────────────────────────
// By default: LUCENT_LOG_FILE if set (appended, line-buffered), otherwise stderr. Installing a sink
// replaces that — the sink receives the FULLY FORMATTED line including the UTC timestamp and
// "[channel] " prefix, minus the trailing newline. Passing nullptr restores the default.
using Sink = std::function<void(Level, std::string_view line)>;
void set_sink(Sink sink);

// Where lines go when no sink is installed and LUCENT_LOG_FILE is unset (that variable names the
// one file instead). Without a file, lines go to the console whatever `console` says.
struct LogOutputs {
  std::string file;    // every line appended; readable by other programs while open; empty: none
  bool console = true; // stderr when the process has one, logcat on Android
  // Once `file` holds this many bytes it becomes `<file>.1`, replacing the one before, and a new
  // `file` starts, so the two never pass twice this; 0: no bound. LUCENT_LOG_FILE is never moved.
  std::uint64_t max_bytes = 0;
};
void set_log_outputs(LogOutputs outputs);

// ── Building a line in pieces ───────────────────────────────────────────────────────────────────
// Some output is a row assembled in a loop — a hex dump, a register grid, a column of counters. The
// logger emits one whole line per call, so those cannot call it per piece. Accumulate, then flush:
//
//     lucent::Line row;
//     row.add("  {:08x}:", addr);
//     for (auto b : bytes) row.add(" {:02x}", b);
//     row.flush(lucent::Level::Info, "mem");
//
// Truncation-safe: past the cap it appends "..." and stops accepting more.
class Line {
public:
#if LUCENT_HAS_FORMAT
  template <class... Args> Line &add(detail::FormatString<Args...> fmt, Args &&...args) {
    append(detail::format(fmt, std::forward<Args>(args)...));
    return *this;
  }
#endif
  // Emits the accumulated text as one line and clears it. A no-op when nothing was added, so a loop
  // that produced no pieces prints nothing rather than an empty "[chan] ".
  void flush(Level level, std::string_view channel);
  // Same, but gated on the channel like debug().
  void flush_debug(std::string_view channel);
  void flush_debug(const Channel &channel);

  bool empty() const {
    return text_.empty();
  }
  std::string_view view() const {
    return text_;
  }
  void clear() {
    text_.clear();
    truncated_ = false;
  }

  static constexpr std::size_t kMaxLength = 4096;

private:
  void append(std::string_view piece);
  std::string text_;
  bool truncated_ = false;
};

} // namespace lucent
