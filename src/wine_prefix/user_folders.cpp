#include "lucent/wine_prefix.h"

#include "lucent/log.h"
#include "private.h"

#ifndef _WIN32
#include <pwd.h>
#include <unistd.h>
#endif

#include <array>
#include <string>
#include <system_error>
#include <vector>

namespace lucent::wine_prefix {

namespace fs = std::filesystem;

namespace {

constexpr const char *kProtonUser = "steamuser";
// What a plain Wine links to the player's own folders when it is missing.
constexpr std::array<const char *, 6> kLinkedFolders = {"Desktop", "Documents", "Downloads",
                                                        "Music",   "Pictures",  "Videos"};

bool is_there(const fs::path &path) {
  return fs::exists(fs::symlink_status(path));
}

void link_name(const fs::path &users, const std::string &name, const std::string &folder) {
  std::error_code error;
  fs::create_directory_symlink(folder, users / name, error);
  if (error) {
    warn("prefix", "cannot make {} lead to {}: {}", (users / name).string(), folder,
         error.message());
    return;
  }
  info("prefix", "{} leads to {}", (users / name).string(), folder);
}

} // namespace

#if defined(_WIN32)
std::string login() {
  return {};
}
#else
std::string login() {
  constexpr std::size_t kEntryBytes = 16384;
  std::vector<char> buffer(kEntryBytes);
  passwd entry{};
  passwd *found = nullptr;
  const bool known = ::getpwuid_r(::getuid(), &entry, buffer.data(), buffer.size(), &found) == 0 &&
                     found != nullptr;
  return known && entry.pw_name != nullptr ? entry.pw_name : "";
}
#endif

void set_aside(const fs::path &folder) {
  const std::string wanted = folder.string() + ".before-joined";
  fs::path name = wanted;
  for (int number = 2; is_there(name); ++number) {
    name = wanted + "-" + std::to_string(number);
  }
  fs::rename(folder, name);
  info("prefix", "{} is kept as {}", folder.string(), name.filename().string());
}

void join_user_folders(const fs::path &users, const std::string &login) {
  if (login.empty() || login == kProtonUser) {
    return;
  }
  const fs::path proton = users / kProtonUser;
  const fs::path plain = users / login;
  if (!is_there(plain)) {
    if (fs::is_directory(proton)) {
      link_name(users, login, kProtonUser);
    }
    return;
  }
  if (!is_there(proton)) {
    if (fs::is_directory(plain)) {
      link_name(users, kProtonUser, login);
    }
    return;
  }
  if (!fs::is_directory(plain) || !fs::is_directory(proton) || fs::equivalent(plain, proton)) {
    return;
  }
  merge_files(plain, proton, login);
  for (const char *name : kLinkedFolders) {
    if (!fs::is_symlink(plain / name)) {
      continue;
    }
    if (!is_there(proton / name)) {
      fs::rename(plain / name, proton / name);
    } else {
      copy_newer_files(plain / name, proton / name, login);
    }
  }
  set_aside(plain);
  link_name(users, login, kProtonUser);
}

void make_user_folders(const fs::path &users, const std::string &login) {
  const fs::path user = user_folder(users, login);
  fs::create_directories(user);
  for (const char *name : kLinkedFolders) {
    if (!is_there(user / name)) {
      fs::create_directory(user / name);
    }
  }
  join_user_folders(users, login);
}

fs::path user_folder(const fs::path &users, const std::string &login) {
  std::error_code error;
  const bool plain_only = !login.empty() && !fs::is_directory(users / kProtonUser, error) &&
                          fs::is_directory(users / login, error);
  return users / (plain_only ? login : kProtonUser);
}

} // namespace lucent::wine_prefix
