#include "lucent/wine_prefix.h"

#include "lucent/log.h"
#include "lucent/text.h"
#include "private.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace lucent::wine_prefix {

namespace fs = std::filesystem;

namespace {

// The entry of `dir` named `name`, else one that differs in ASCII case only, as the folder spells
// it: a Mac's folders open either way.
std::optional<fs::path> entry_named(const fs::path &dir, const std::string &name) {
  std::error_code error;
  std::optional<fs::path> folded;
  for (const fs::directory_entry &entry : fs::directory_iterator(dir, error)) {
    fs::path file = entry.path().filename();
    if (file == name) {
      return file;
    }
    if (!folded && text::ascii_iequals(file.string(), name)) {
      folded = file;
    }
  }
  return folded;
}

bool same_bytes(const fs::path &a, const fs::path &b) {
  return fs::file_size(a) == fs::file_size(b) && read_whole(a) == read_whole(b);
}

bool is_own_folder(const fs::path &folder) {
  std::error_code error;
  return fs::is_directory(folder, error) && !fs::is_symlink(folder, error);
}

std::vector<fs::path> files_under(const fs::path &folder) {
  std::vector<fs::path> files;
  for (auto it = fs::recursive_directory_iterator(folder); it != fs::recursive_directory_iterator();
       ++it) {
    if (it->is_symlink()) {
      it.disable_recursion_pending();
    } else if (it->is_regular_file()) {
      files.push_back(it->path());
    }
  }
  return files;
}

// A name beside `file` that nothing has.
fs::path older_name(const fs::path &file, std::string_view origin) {
  const std::string wanted = file.string() + ".older-" + std::string(origin);
  fs::path name = wanted;
  for (int number = 2; fs::exists(fs::symlink_status(name)); ++number) {
    name = wanted + "-" + std::to_string(number);
  }
  return name;
}

void copy_if_newer(const fs::path &file, const fs::path &folder, std::string_view origin) {
  const fs::path target = path_under(folder, file.filename().string());
  try {
    const bool there = fs::exists(target);
    if (there &&
        (fs::last_write_time(file) <= fs::last_write_time(target) || same_bytes(file, target))) {
      return;
    }
    const fs::path partial = target.string() + ".part";
    fs::copy_file(file, partial, fs::copy_options::overwrite_existing);
    fs::last_write_time(partial, fs::last_write_time(file));
    if (there) {
      fs::rename(target, older_name(target, origin));
    }
    fs::rename(partial, target);
    info("prefix", "{} copied to {}", file.string(), target.string());
  } catch (const fs::filesystem_error &failure) {
    warn("prefix", "{} not copied: {}", file.string(), failure.what());
  }
}

} // namespace

std::string read_whole(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

fs::path path_under(const fs::path &folder, std::string_view relative) {
  std::string portable(relative);
  for (char &c : portable) {
    if (c == '\\') {
      c = '/';
    }
  }
  while (!portable.empty() && portable.back() == '/') {
    portable.pop_back();
  }
  // Windows names match regardless of case: `game.exe` is the folder's `Game.exe`.
  fs::path resolved = folder;
  for (const fs::path &part : fs::path(portable).lexically_normal()) {
    resolved /= entry_named(resolved, part.string()).value_or(part);
  }
  return resolved.lexically_normal();
}

void merge_files(const fs::path &from, const fs::path &to, std::string_view origin) {
  if (!is_own_folder(from)) {
    return;
  }
  std::size_t moved = 0;
  std::size_t kept_older = 0;
  for (const fs::path &file : files_under(from)) {
    const fs::path target = path_under(to, fs::relative(file, from).string());
    fs::create_directories(target.parent_path());
    if (!fs::exists(target)) {
      fs::rename(file, target);
      ++moved;
      continue;
    }
    if (same_bytes(file, target)) {
      continue;
    }
    const fs::path older = older_name(target, origin);
    if (fs::last_write_time(file) > fs::last_write_time(target)) {
      fs::rename(target, older);
      fs::rename(file, target);
    } else {
      fs::rename(file, older);
    }
    warn("prefix", "{} differs between prefixes; the newer stays, the older is {}", target.string(),
         older.filename().string());
    ++kept_older;
  }
  if (moved + kept_older > 0) {
    info("prefix", "{}: {} files moved to {}, {} older copies kept", from.string(), moved,
         to.string(), kept_older);
  }
}

void copy_newer_files(const fs::path &outside, const fs::path &inside, std::string_view origin) {
  std::error_code error;
  if (!fs::is_directory(outside, error) || !is_own_folder(inside) ||
      fs::equivalent(outside, inside)) {
    return;
  }
  std::set<fs::path> folders;
  for (const fs::path &file : files_under(inside)) {
    if (file.parent_path() != inside) {
      folders.insert(fs::relative(file.parent_path(), inside));
    }
  }
  for (const fs::path &folder : folders) {
    const fs::path source = path_under(outside, folder.string());
    // The player's own folders may be closed to programs, as macOS closes them until asked.
    for (fs::directory_iterator it(source, error); !error && it != fs::directory_iterator();
         it.increment(error)) {
      if (it->is_regular_file(error)) {
        copy_if_newer(it->path(), inside / folder, origin);
      }
    }
    if (error && error != std::errc::no_such_file_or_directory) {
      warn("prefix", "cannot read {}: {}", source.string(), error.message());
    }
  }
}

} // namespace lucent::wine_prefix
