#include <lucent/privacy.h>

#include <cstdio>
#include <string>
#include <string_view>

// A log or report that leaves the computer must not say whose it was, and must still say what
// happened.
namespace {

int g_failures = 0;

const lucent::privacy::Identity &anna() {
  static const lucent::privacy::Identity identity{
      .homes = {"/home/anna", "/Users/anna", R"(C:\Users\Anna Berg)", R"(\??\Z:\home\anna)"},
      .names = {"anna", "Anna Berg", "user"},
      .computers = {"annas-tower", "fedora"}};
  return identity;
}

void expect(std::string_view text, std::string_view expected) {
  const std::string got = lucent::privacy::anonymise(text, anna());
  if (got != expected) {
    std::fprintf(stderr, "FAIL %.*s\n  gave %s\n  not  %.*s\n", static_cast<int>(text.size()),
                 text.data(), got.c_str(), static_cast<int>(expected.size()), expected.data());
    ++g_failures;
  }
}

void home_in_every_spelling() {
  expect("open /home/anna/games/a.iso", "open ~/games/a.iso");
  expect("open /Users/anna/Library", "open ~/Library");
  expect(R"(open C:\Users\Anna Berg\AppData)", R"(open ~\AppData)");
  expect("open C:/Users/Anna Berg/AppData", "open ~/AppData");
  expect(R"(open Z:\home\anna\games)", R"(open ~\games)");
  expect(R"(open z:/home/anna/games)", "open ~/games");
  expect(R"({"path":"C:\\Users\\Anna Berg\\a.log"})", R"({"path":"~\\a.log"})");
  expect(R"(c:\users\anna berg\x)", R"(~\x)");
  expect("file:///home/anna/x", "file:~/x");
  expect("HOME=/home/anna", "HOME=~");
  expect("PATH=/home/anna/bin:/home/anna/.local/bin:/usr/bin", "PATH=~/bin:~/.local/bin:/usr/bin");
  expect("cannot open /home/anna.", "cannot open ~.");
}

void name_elsewhere() {
  expect("/run/media/anna/disk/a.iso", "/run/media/<user>/disk/a.iso");
  expect("/mnt/games/Anna Berg/save", "/mnt/games/<user>/save");
  expect("/mnt/games/Anna%20Berg/save", "/mnt/games/<user>/save");
  expect("anna@annas-tower: started", "<user>@<computer>: started");
  expect("/var/home/anna/x", "/var/home/<user>/x");
}

void other_accounts() {
  expect("/home/bert/x and /home/annabel/y", "/home/<user>/x and /home/<user>/y");
  expect(R"(D:\Users\Bert Holm\x)", R"(D:\Users\<user>\x)");
  expect("copied /home/bert to /media/x", "copied /home/<user> to /media/x");
  expect("/run/host/home/bert/x", "/run/host/home/<user>/x");
  expect("/opt/prefix/drive_c/users/bert/x", "/opt/prefix/drive_c/users/<user>/x");
  expect(R"(C:\Users\BERTHO~1\x)", R"(C:\Users\<user>\x)");
}

void the_rest_stays() {
  for (const std::string_view text :
       {"", "/", "/home", "/home/", "Fedora Linux 45, user interface scale 2",
        "loaded data/home/room.bin and levels/users/list.txt", "savannah annals",
        R"(C:\Users\Public\Documents)", "/home/deck/.local/share",
        "https://home/page and https://example.org/home/page", "C:\\", "a/b\\c"}) {
    expect(text, text);
  }
}

// What a program on this computer prints about itself, with nothing told beforehand.
void this_computer() {
  const lucent::privacy::Identity here = lucent::privacy::this_identity();
  for (const std::string &home : here.homes) {
    if (home.size() < 6) {
      continue; // "/" or "/root" of a container
    }
    const std::string got = lucent::privacy::anonymise("open " + home + "/x.log");
    if (got.find(home) != std::string::npos) {
      std::fprintf(stderr, "FAIL this computer's home folder is still in: %s\n", got.c_str());
      ++g_failures;
    }
  }
}

} // namespace

int main() {
  home_in_every_spelling();
  name_elsewhere();
  other_accounts();
  the_rest_stays();
  this_computer();
  if (g_failures != 0) {
    return 1;
  }
  std::printf("lucent_privacy_tests: all checks passed\n");
  return 0;
}
