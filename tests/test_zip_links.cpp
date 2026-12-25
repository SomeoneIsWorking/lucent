#include "lucent/zip.h"
#include "test_environment.h"
#include "zip_fixture.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace zip_test;

namespace {

constexpr const char *kOutput = "zip-links-output";

bool extract(const std::vector<unsigned char> &bytes, std::vector<fs::path> &files,
             std::string &error) {
  return lucent::zip::extract_archive(std::span<const std::uint8_t>{bytes.data(), bytes.size()},
                                      kOutput, files, error);
}

std::string content(const fs::path &file) {
  std::ifstream input(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// Links as an app has them: a framework's, one of which leads through another, and a library's
// second name. A link stands before the file it leads to.
bool app_links_are_made() {
  const auto archive =
      make_archive({{"X.app/Contents/Frameworks/F.framework/F", "Versions/Current/F", 0, link_mode},
                    {"X.app/Contents/Frameworks/F.framework/Versions/Current", "A", 8, link_mode},
                    {"X.app/Contents/Frameworks/F.framework/Versions/A/F", "code", 8},
                    {"X.app/Contents/MacOS/lib", "../Frameworks/./F.framework", 0, link_mode}});
  std::vector<fs::path> files;
  std::string error;
  const bool made = extract(archive, files, error);
  const fs::path contents = fs::path{kOutput} / "X.app/Contents";
  const bool right =
      made && files.size() == 1 && fs::is_symlink(contents / "Frameworks/F.framework/F") &&
      fs::read_symlink(contents / "Frameworks/F.framework/Versions/Current") == "A" &&
      content(contents / "Frameworks/F.framework/F") == "code" &&
      content(contents / "MacOS/lib/F") == "code";
  fs::remove_all(kOutput);
  if (!right) {
    std::cerr << "an app's links were not made: " << error << "\n";
  }
  return right;
}

bool refused(const char *what, const std::vector<unsigned char> &archive) {
  std::vector<fs::path> files;
  std::string error;
  const bool taken = extract(archive, files, error);
  const bool clean = !fs::exists(fs::symlink_status(kOutput)) &&
                     !fs::exists(std::string{kOutput} + ".lucent-stage") &&
                     !fs::exists("zip-links-escaped");
  fs::remove_all(kOutput);
  if (taken || error.empty() || !clean) {
    std::cerr << what << " was not refused cleanly: " << error << "\n";
    return false;
  }
  return true;
}

bool escapes_are_refused() {
  bool good = true;
  for (const char *target : {"/etc/passwd", "..", "../zip-links-escaped", "a/../../x", "a/..",
                             "./../x", "", "..\\x", "C:x"}) {
    good = refused(target, make_archive({{"link", target, 0, link_mode}})) && good;
  }
  good = refused("one level too many",
                 make_archive({{"a/b/link", "../../../zip-links-escaped", 0, link_mode}})) &&
         good;
  good = refused("a target with a zero byte",
                 make_archive({{"link", std::string("a\0b", 3), 0, link_mode}})) &&
         good;
  good = refused("an overlong target",
                 make_archive({{"link", std::string(5000, 'a'), 8, link_mode}})) &&
         good;
  // ".." behind a name that is itself a link.
  good = refused("a way out through another link",
                 make_archive({{"a/b/c/up", "../../..", 0, link_mode},
                               {"link", "a/b/c/up/../zip-links-escaped", 0, link_mode}})) &&
         good;
  // Files that would be written where a link leads.
  good = refused("a file below a link",
                 make_archive({{"dir", "elsewhere", 0, link_mode}, {"dir/file", "x", 0}})) &&
         good;
  good = refused("a file below a link in other letters",
                 make_archive({{"Dir", "elsewhere", 0, link_mode}, {"dir/file", "x", 0}})) &&
         good;
  good = refused("a link in a file's place",
                 make_archive({{"name", "x", 0}, {"NAME", "elsewhere", 0, link_mode}})) &&
         good;
  good =
      refused("a link named as a directory", make_archive({{"dir/", "x", 0, link_mode}})) && good;
  return good;
}

// A link's target is no content: neither a file to find nor an archive to open.
bool links_are_never_matched() {
  const auto archive = make_archive({{"game.exe", "other", 0, link_mode}, {"other", "a game", 0}});
  fs::path found;
  std::string error;
  const bool matched = lucent::zip::extract_unique_install(
      std::span<const std::uint8_t>{archive.data(), archive.size()}, kOutput,
      [](std::string_view name, auto) {
        return name == "game.exe";
      },
      found, error);
  fs::remove_all(kOutput);
  if (matched) {
    std::cerr << "a link was matched as a file\n";
  }
  return !matched;
}

} // namespace

int main() {
  return lucent::test::run_main([] {
#ifdef _WIN32
    // Making a link takes a right that a Windows user seldom has.
    const bool made = true;
#else
    const bool made = app_links_are_made();
#endif
    const bool good = escapes_are_refused() && links_are_never_matched() && made;
    if (good) {
      std::cout << "zip: links inside are made, links that lead out are refused\n";
    }
    return good ? 0 : 1;
  });
}
