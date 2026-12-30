// A prefix whose Wine changes, between Proton's and another and between processors: every save and
// every game's setting is where the game looks.
#include "lucent/wine_prefix.h"

#include <sys/stat.h>

#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace {

namespace fs = std::filesystem;
namespace wine_prefix = lucent::wine_prefix;

constexpr const char *kLogin = "player";
constexpr std::uint16_t kArm64 = 0xaa64;
constexpr std::uint16_t kX64 = 0x8664;

// `age` in hours before now.
void save(const fs::path &file, const std::string &text, int age) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
  fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(age));
}

std::string text_of(const fs::path &file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The start of a PE file for `machine`, as Wine's kernel32 has it.
void system_file(const fs::path &file, std::uint16_t machine) {
  constexpr std::size_t kHeader = 0x40;
  std::string bytes(kHeader, '\0');
  bytes[0x3c] = static_cast<char>(kHeader);
  bytes += std::string("PE\0\0", 4);
  bytes += static_cast<char>(machine % 256);
  bytes += static_cast<char>(machine / 256);
  save(file, bytes, 0);
}

fs::path runner(const fs::path &build, const char *files, std::uint16_t machine) {
  save(build / "bin" / "wine", "", 0);
  system_file(build / "lib" / "wine" / files / "kernel32.dll", machine);
  return build / "bin" / "wine";
}

std::string game_key(const std::string &name, int written, const std::string &value) {
  return "[Software\\\\" + name + "] " + std::to_string(written) + "\n\"level\"=\"" + value +
         "\"\n\n";
}

void test_change_from_proton(const fs::path &users) {
  save(users / "steamuser" / "Documents" / "Game" / "a.sav", "proton", 5);
  wine_prefix::join_user_folders(users, kLogin);
  assert(text_of(users / kLogin / "Documents" / "Game" / "a.sav") == "proton");
  assert(wine_prefix::user_folder(users, kLogin) == users / "steamuser");
}

void test_change_to_proton(const fs::path &users) {
  save(users / kLogin / "Saved Games" / "a.sav", "plain", 5);
  assert(wine_prefix::user_folder(users, kLogin) == users / kLogin);
  wine_prefix::join_user_folders(users, kLogin);
  assert(text_of(users / "steamuser" / "Saved Games" / "a.sav") == "plain");
}

void test_two_folders(const fs::path &root) {
  const fs::path users = root / "users";
  const fs::path own = root / "home" / "Documents";
  save(users / "steamuser" / "AppData" / "Game" / "Slot.sav", "older", 9);
  save(users / kLogin / "AppData" / "game" / "slot.sav", "newer", 2);
  save(users / "steamuser" / "Documents" / "My Games" / "a.sav", "older", 9);
  save(own / "My Games" / "a.sav", "newer", 2);
  save(own / "letter.txt", "not a game's", 2);
  fs::create_directory_symlink(own, users / kLogin / "Documents");
  wine_prefix::join_user_folders(users, kLogin);
  const fs::path user = users / "steamuser";
  assert(text_of(user / "AppData" / "Game" / "Slot.sav") == "newer");
  assert(text_of(user / "AppData" / "Game" / "Slot.sav.older-player") == "older");
  assert(text_of(user / "Documents" / "My Games" / "a.sav") == "newer");
  assert(!fs::exists(user / "Documents" / "letter.txt"));
  assert(text_of(own / "My Games" / "a.sav") == "newer");
  assert(fs::is_directory(users / "player.before-joined"));
  assert(fs::is_symlink(users / kLogin));
}

void test_new_prefix(const fs::path &users) {
  wine_prefix::join_user_folders(users, kLogin);
  assert(!fs::exists(users));
  wine_prefix::make_user_folders(users, kLogin);
  assert(fs::is_directory(users / kLogin / "Desktop"));
  assert(!fs::is_symlink(users / "steamuser" / "Documents"));
}

#ifndef _WIN32
void test_update_needed(const fs::path &root) {
  const fs::path wine = root / "build" / "bin" / "wine";
  const fs::path prefix = root / "prefix";
  save(root / "build" / "share" / "wine" / "wine.inf", "", 5);
  fs::create_directories(prefix);
  assert(wine_prefix::needs_update(prefix, wine));
  const auto stamp = [&](const std::string &text) {
    std::ofstream(prefix / ".update-timestamp") << text;
    return wine_prefix::needs_update(prefix, wine);
  };
  struct stat info{};
  assert(::stat((root / "build" / "share" / "wine" / "wine.inf").c_str(), &info) == 0);
  assert(!stamp(std::to_string(info.st_mtime) + "\n"));
  assert(stamp("1\n"));
  assert(!stamp("disable\n"));
  assert(!wine_prefix::needs_update(prefix, root / "none" / "bin" / "wine"));
}
#endif

void test_two_processors(const fs::path &root) {
  const fs::path arm = runner(root / "arm", "aarch64-windows", kArm64);
  const fs::path intel = runner(root / "intel", "x86_64-windows", kX64);
  const fs::path home = root / "prefix";
  const fs::path second = root / "prefix-arm64";
  assert(wine_prefix::prefix_for(home, arm) == home);
  system_file(home / "drive_c" / "windows" / "system32" / "kernel32.dll", kX64);
  assert(wine_prefix::prefix_for(home, intel) == home);
  assert(wine_prefix::prefix_for(home, arm) == second);
  assert(wine_prefix::prefix_for(home, root / "unknown" / "bin" / "wine") == home);

  save(home / "drive_c" / "users" / "steamuser" / "a.sav", "intel", 5);
  save(second / "drive_c" / "users" / kLogin / "b.sav", "arm64", 5);
  wine_prefix::join_user_folders(home / "drive_c" / "users", kLogin);
  wine_prefix::share_folders(home, second, kLogin);
  assert(text_of(second / "drive_c" / "users" / kLogin / "a.sav") == "intel");
  assert(text_of(home / "drive_c" / "users" / "steamuser" / "b.sav") == "arm64");
  assert(wine_prefix::other_prefixes(home, second) == std::vector<fs::path>{home});
  assert(wine_prefix::other_prefixes(home, home) == std::vector<fs::path>{second});
  assert(!wine_prefix::is_in_use(home));

  const std::string header = "WINE REGISTRY Version 2\n\n";
  save(home / "user.reg",
       header + game_key("Studio\\\\Game", 100, "7") + game_key("Wine", 100, "intel's"), 5);
  wine_prefix::carry_game_keys(home, second);
  assert(text_of(second / "user.reg").starts_with(header));
  assert(text_of(second / "user.reg").find("\"7\"") != std::string::npos);
  save(second / "user.reg", header + game_key("Wine", 50, "arm64's"), 0);
  wine_prefix::carry_game_keys(home, second);
  assert(text_of(second / "user.reg").find("\"7\"") != std::string::npos);
  assert(text_of(second / "user.reg").find("intel's") == std::string::npos);
  save(second / "user.reg", header + game_key("Studio\\\\Game", 300, "9"), 0);
  wine_prefix::carry_game_keys(second, home);
  assert(text_of(home / "user.reg").find("\"9\"") != std::string::npos);
  assert(text_of(home / "user.reg.older").find("\"7\"") != std::string::npos);
  wine_prefix::carry_game_keys(second, home);
  assert(wine_prefix::registry_keys(home) == 2);
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    return 2;
  }
  const fs::path root = fs::absolute(argv[1]);
  fs::remove_all(root);
  test_change_from_proton(root / "from-proton" / "users");
  test_change_to_proton(root / "to-proton" / "users");
  test_two_folders(root / "two-folders");
  test_new_prefix(root / "new" / "users");
#ifndef _WIN32
  test_update_needed(root / "update");
#endif
  test_two_processors(root / "two-processors");
  std::puts("wine_prefix: ok");
  return 0;
}
