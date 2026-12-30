#include "lucent/wine_prefix.h"

#include "lucent/log.h"
#include "private.h"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>

namespace lucent::wine_prefix {

namespace fs = std::filesystem;

namespace {

constexpr std::array<const char *, 2> kProcessors = {"arm64", "x86_64"};
constexpr const char *kSystemFile = "kernel32.dll";

// The processor `wine`'s own system files are for; empty when they are not where a build has them.
std::string processor_of_wine(const fs::path &wine) {
  for (const char *processor : {"aarch64", "x86_64"}) {
    if (const fs::path file = builtin_file(wine, processor, kSystemFile); !file.empty()) {
      return processor_of(file);
    }
  }
  return {};
}

std::string processor_of_prefix(const fs::path &prefix) {
  return processor_of(prefix / "drive_c" / "windows" / "system32" / kSystemFile);
}

fs::path own_prefix(const fs::path &shared, const std::string &processor) {
  return shared.string() + "-" + processor;
}

} // namespace

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
fs::path prefix_for(const fs::path &shared, const fs::path &wine) {
  const std::string made_for = processor_of_prefix(shared);
  if (made_for.empty()) {
    return shared;
  }
  const std::string processor = processor_of_wine(wine);
  return processor.empty() || processor == made_for ? shared : own_prefix(shared, processor);
}

std::vector<fs::path> other_prefixes(const fs::path &shared, const fs::path &root) {
  std::vector<fs::path> others;
  std::error_code error;
  for (const char *processor : kProcessors) {
    if (const fs::path own = own_prefix(shared, processor);
        own != root && fs::is_directory(own, error)) {
      others.push_back(own);
    }
  }
  if (root != shared) {
    others.push_back(shared);
  }
  return others;
}

void share_folders(const fs::path &shared, const fs::path &own, const std::string &login) {
  join_user_folders(own / "drive_c" / "users", login);
  for (const char *name : {"users", "ProgramData"}) {
    const fs::path theirs = shared / "drive_c" / name;
    const fs::path ours = own / "drive_c" / name;
    if (fs::is_symlink(ours)) {
      continue;
    }
    fs::create_directories(theirs);
    fs::create_directories(ours.parent_path());
    if (fs::is_directory(ours)) {
      merge_files(ours, theirs, own.filename().string());
      set_aside(ours);
    }
    fs::create_directory_symlink(fs::relative(theirs, ours.parent_path()), ours);
    info("prefix", "{} leads to {}", ours.string(), theirs.string());
  }
}

#ifdef _WIN32
bool needs_update(const fs::path &, const fs::path &) {
  return false;
}

bool is_in_use(const fs::path &) {
  return false;
}
#else
bool needs_update(const fs::path &prefix, const fs::path &wine) {
  // Wine notes the time of the wine.inf it set the prefix up from.
  const fs::path inf = wine.parent_path().parent_path() / "share" / "wine" / "wine.inf";
  struct stat info{};
  if (::stat(inf.c_str(), &info) != 0) {
    return false;
  }
  std::ifstream stamp(prefix / ".update-timestamp");
  std::string recorded;
  stamp >> recorded;
  return !recorded.starts_with("disable") && recorded != std::to_string(info.st_mtime);
}

bool is_in_use(const fs::path &prefix) {
  struct stat info{};
  if (::stat(prefix.c_str(), &info) != 0) {
    return false;
  }
  // Where every wineserver of the prefix holds its lock (Wine's server/request.c).
  std::array<char, 96> lock{};
  std::snprintf(lock.data(), lock.size(), "/tmp/.wine-%lu/server-%llx-%llx/lock",
                static_cast<unsigned long>(::getuid()),
                static_cast<unsigned long long>(info.st_dev),
                static_cast<unsigned long long>(info.st_ino));
  const int file = ::open(lock.data(), O_RDWR | O_CLOEXEC);
  if (file < 0) {
    return false;
  }
  struct flock held{};
  held.l_type = F_WRLCK;
  held.l_whence = SEEK_SET;
  held.l_len = 1;
  const bool in_use = ::fcntl(file, F_GETLK, &held) == 0 && held.l_type != F_UNLCK;
  ::close(file);
  return in_use;
}
#endif

} // namespace lucent::wine_prefix
