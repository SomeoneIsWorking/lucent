#include "lucent/wine_prefix.h"

#include "lucent/log.h"
#include "lucent/platform.h"
#include "private.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace lucent::wine_prefix {

namespace fs = std::filesystem;

namespace {

// HKCU keys that are Wine's or Windows' own, not a game's.
constexpr std::array<std::string_view, 5> kSystemKeys = {
    "Software\\\\Wine", "Software\\\\Microsoft", "Software\\\\Classes", "Software\\\\Policies",
    "Software\\\\Valve"};

struct Section {
  std::string key;
  // When the key was last written, in seconds: `[key] 1798036155`.
  std::int64_t written = 0;
  std::string text;
};

struct Registry {
  std::string header;
  std::vector<Section> sections;
};

Section section_of(std::string_view line) {
  Section section;
  const std::size_t close = line.find("] ");
  if (close != std::string_view::npos) {
    section.key = line.substr(1, close - 1);
    const std::string_view time = line.substr(close + 2);
    std::from_chars(time.data(), time.data() + time.size(), section.written);
  }
  return section;
}

Registry parse_registry(const std::string &text) {
  Registry registry;
  std::string *current = &registry.header;
  for (std::size_t at = 0; at < text.size();) {
    std::size_t end = text.find('\n', at);
    end = end == std::string::npos ? text.size() : end + 1;
    const std::string_view line(text.data() + at, end - at);
    if (line.starts_with('[')) {
      registry.sections.push_back(section_of(line));
      current = &registry.sections.back().text;
    }
    current->append(line);
    at = end;
  }
  return registry;
}

bool is_game_key(std::string_view key) {
  return key.starts_with("Software\\\\") &&
         std::ranges::none_of(kSystemKeys, [&](std::string_view system) {
           return key == system || key.starts_with(std::string(system) + "\\\\");
         });
}

void end_with_blank_line(std::string &text) {
  while (!text.ends_with("\n\n")) {
    text += '\n';
  }
}

} // namespace

void carry_game_keys(const fs::path &from, const fs::path &to) {
  const fs::path file = to / "user.reg";
  std::error_code error;
  if (!fs::is_regular_file(from / "user.reg", error)) {
    return;
  }
  const Registry source = parse_registry(read_whole(from / "user.reg"));
  Registry target = parse_registry(read_whole(file));
  if (target.header.empty()) {
    target.header = source.header;
  }
  std::size_t added = 0;
  std::size_t replaced = 0;
  std::string older;
  for (const Section &theirs : source.sections) {
    if (!is_game_key(theirs.key)) {
      continue;
    }
    const auto ours = std::ranges::find(target.sections, theirs.key, &Section::key);
    if (ours == target.sections.end()) {
      target.sections.push_back(theirs);
      ++added;
    } else if (theirs.written > ours->written && theirs.text != ours->text) {
      older += ours->text;
      end_with_blank_line(older);
      *ours = theirs;
      ++replaced;
    }
  }
  if (added + replaced == 0) {
    return;
  }
  if (!older.empty()) {
    std::ofstream(to / "user.reg.older", std::ios::binary | std::ios::app) << older;
  }
  std::string text = target.header;
  for (Section &section : target.sections) {
    end_with_blank_line(section.text);
    text += section.text;
  }
  if (std::string failure; !platform::write_file_atomically(file, text, failure)) {
    throw std::runtime_error(failure);
  }
  info("prefix", "{} registry keys from {} added to {}, {} replaced by newer ones", added,
       from.string(), to.string(), replaced);
}

std::size_t registry_keys(const fs::path &prefix) {
  return parse_registry(read_whole(prefix / "user.reg")).sections.size();
}

} // namespace lucent::wine_prefix
