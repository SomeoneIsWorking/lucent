#include <lucent/privacy.h>

#include <lucent/text.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pwd.h>
#include <unistd.h>
#endif

namespace lucent::privacy {

namespace {

constexpr std::string_view kHome = "~";
constexpr std::string_view kUser = "<user>";
constexpr std::string_view kComputer = "<computer>";

bool is_separator(char ch) {
  return ch == '/' || ch == '\\';
}

bool is_letter(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

// A letter or digit; every byte of a non-ASCII character counts as one.
bool is_word(char ch) {
  return is_letter(ch) || (ch >= '0' && ch <= '9') || static_cast<unsigned char>(ch) >= 0x80;
}

// A character after which a separator goes on with a path instead of beginning one.
bool goes_on(char ch) {
  return is_word(ch) || is_separator(ch) || ch == '_' || ch == '-' || ch == '.' || ch == '~' ||
         ch == '>';
}

template <std::size_t N>
bool is_one_of(std::string_view name, const std::array<std::string_view, N> &list) {
  return std::ranges::any_of(list, [name](std::string_view entry) {
    return text::ascii_iequals(name, entry);
  });
}

// Account and computer names that tell nobody apart.
bool is_shared_name(std::string_view name) {
  static constexpr std::array<std::string_view, 39> kShared = {
      "admin",     "administrator", "all users", "android", "archlinux", "bazzite",
      "computer",  "crossover",     "debian",    "deck",    "default",   "default user",
      "desktop",   "fedora",        "game",      "gamer",   "guest",     "home",
      "laptop",    "linux",         "localhost", "mobile",  "nobody",    "nobara",
      "owner",     "player",        "public",    "root",    "shared",    "steam",
      "steamdeck", "steamuser",     "system",    "test",    "ubuntu",    "user",
      "users",     "windows",       "wine"};
  return is_one_of(name, kShared);
}

// The part of a text from `begin` up to `end`.
struct Span {
  std::size_t begin;
  std::size_t end;
};

// Text with some of its spans replaced, built from left to right.
class Rewriter {
public:
  explicit Rewriter(std::string_view text) : text_(text) {
  }
  void replace(Span span, std::string_view with) {
    out_.append(text_, copied_, span.begin - copied_);
    out_ += with;
    copied_ = span.end;
  }
  std::string finish() {
    out_.append(text_, copied_);
    return std::move(out_);
  }

private:
  std::string_view text_;
  std::string out_;
  std::size_t copied_ = 0;
};

std::size_t after_separators(std::string_view text, std::size_t at) {
  while (at < text.size() && is_separator(text[at])) {
    ++at;
  }
  return at;
}

// Whether the run of separators beginning at `at` begins a path: not one inside a path, and not
// the two slashes of "http://".
bool begins_path(std::string_view text, std::size_t at) {
  if (at == 0) {
    return true;
  }
  if (goes_on(text[at - 1])) {
    return false;
  }
  const bool address = text[at - 1] == ':' && at >= 3 && is_word(text[at - 2]) &&
                       is_word(text[at - 3]) && text[at] == '/' &&
                       after_separators(text, at) == at + 2;
  return !address;
}

// "/home/anna", "C:\Users\anna" or Wine's "\??\Z:\home\anna" as {"home", "anna"}: its folders
// without a drive.
std::vector<std::string_view> folders_of(std::string_view path) {
  for (const std::string_view prefix : {R"(\??\)", R"(\\?\)"}) {
    if (path.starts_with(prefix)) {
      path.remove_prefix(prefix.size());
    }
  }
  if (path.size() >= 2 && is_letter(path[0]) && path[1] == ':') {
    path.remove_prefix(2);
  }
  std::vector<std::string_view> folders;
  if (path.empty() || !is_separator(path.front())) {
    return folders; // not an absolute path
  }
  for (std::size_t at = after_separators(path, 0); at < path.size();) {
    const std::size_t end = std::min(path.find_first_of("/\\", at), path.size());
    folders.push_back(path.substr(at, end - at));
    at = after_separators(path, end);
  }
  return folders;
}

// Whether a folder's name ends at `at`: "/home/anna" is not in "/home/annabel" or "/home/anna.old".
bool ends_folder(std::string_view text, std::size_t at) {
  if (at >= text.size()) {
    return true;
  }
  if (text[at] == '.') {
    return at + 1 >= text.size() || !is_word(text[at + 1]);
  }
  return !is_word(text[at]) && text[at] != '_' && text[at] != '-';
}

// Where `folders` end in `text`, when they stand there from `at` on.
std::optional<std::size_t> match_folders(std::string_view text, std::size_t at,
                                         const std::vector<std::string_view> &folders) {
  for (const std::string_view folder : folders) {
    const std::size_t name = after_separators(text, at);
    if (name == at || !text::ascii_iequals(text.substr(name, folder.size()), folder)) {
      return std::nullopt;
    }
    at = name + folder.size();
  }
  return ends_folder(text, at) ? std::optional(at) : std::nullopt;
}

std::string without_home(std::string_view text, const std::vector<std::string_view> &folders) {
  // "/" is a home on some systems, and "/data" on Android: neither names anyone.
  if (folders.empty() || (folders.size() == 1 && folders[0] != "root")) {
    return std::string(text);
  }
  Rewriter out(text);
  for (std::size_t at = 0; at < text.size();) {
    if (!is_separator(text[at])) {
      ++at;
      continue;
    }
    const std::optional<std::size_t> end =
        begins_path(text, at) ? match_folders(text, at, folders) : std::nullopt;
    if (!end) {
      at = after_separators(text, at);
      continue;
    }
    const bool drive = at >= 2 && text[at - 1] == ':' && is_letter(text[at - 2]) &&
                       (at == 2 || !is_word(text[at - 3]));
    out.replace({drive ? at - 2 : at, *end}, kHome);
    at = *end;
  }
  return out.finish();
}

// Whether the folder whose separators begin at `at` lies where a system keeps its accounts: at the
// root, or below folders that only say which system's root ("/var/home", "/mnt/c/Users",
// "/run/host/home", a Wine prefix's "drive_c/users").
bool holds_accounts(std::string_view text, std::size_t at) {
  static constexpr std::array<std::string_view, 4> kRoots = {"var", "mnt", "run", "host"};
  while (!begins_path(text, at)) {
    std::size_t begin = at;
    while (begin > 0 && !is_separator(text[begin - 1]) && goes_on(text[begin - 1])) {
      --begin;
    }
    const std::string_view parent = text.substr(begin, at - begin);
    if (text::ascii_iequals(parent, "drive_c")) {
      return true;
    }
    const bool root = (parent.size() == 1 && is_letter(parent[0])) || is_one_of(parent, kRoots);
    if (!root || begin == 0 || !is_separator(text[begin - 1])) {
      return false;
    }
    at = begin;
    while (at > 0 && is_separator(text[at - 1])) {
      --at;
    }
  }
  return true;
}

// Where the account folder's name beginning at `at` ends. It may hold spaces, but in "from
// /home/anna to /media" it does not reach the next path.
std::size_t account_end(std::string_view text, std::size_t at) {
  constexpr std::size_t kLongest = 64;
  const std::size_t end =
      std::min(text.find_first_of("/\\<>\"'`|:;,*?()[]{}\t\r\n", at), text.size());
  const std::size_t space = std::min(text.find(' ', at), end);
  const bool folder =
      end < text.size() && is_separator(text[end]) && text[end - 1] != ' ' && end - at <= kLongest;
  return folder ? end : space;
}

// `/home/<anyone>` and `\Users\<anyone>`: another account, or this one in a form nobody told us.
std::string without_accounts(std::string_view text) {
  Rewriter out(text);
  for (std::size_t at = 0; at < text.size();) {
    if (!is_separator(text[at])) {
      ++at;
      continue;
    }
    const std::size_t folder = after_separators(text, at);
    std::size_t folder_end = folder;
    while (folder_end < text.size() && is_letter(text[folder_end])) {
      ++folder_end;
    }
    const std::string_view name = text.substr(folder, folder_end - folder);
    const std::size_t account = after_separators(text, folder_end);
    if (account == folder_end ||
        !(text::ascii_iequals(name, "home") || text::ascii_iequals(name, "users")) ||
        !holds_accounts(text, at)) {
      at = std::max(folder, folder_end);
      continue;
    }
    const std::size_t end = account_end(text, account);
    if (end > account && !is_shared_name(text.substr(account, end - account))) {
      out.replace({account, end}, kUser);
    }
    at = std::max(end, account);
  }
  return out.finish();
}

struct Name {
  std::string_view word;
  std::string_view stands_in; // written in its place
};

std::string without_name(std::string_view text, const Name &name) {
  const std::string_view word = name.word;
  constexpr std::size_t kShortest = 3;
  if (word.size() < kShortest || is_shared_name(word)) {
    return std::string(text);
  }
  const std::string lower_text = text::ascii_lower(text);
  const std::string lower_word = text::ascii_lower(word);
  Rewriter out(text);
  for (std::size_t at = 0; (at = lower_text.find(lower_word, at)) != std::string::npos;) {
    const std::size_t end = at + word.size();
    const bool whole =
        (at == 0 || !is_word(text[at - 1])) && (end >= text.size() || !is_word(text[end]));
    if (whole) {
      out.replace({at, end}, name.stands_in);
    }
    at = whole ? end : at + 1;
  }
  return out.finish();
}

// The longest first, so that a name inside another one leaves no rest of it.
std::vector<std::string> longest_first(std::vector<std::string> texts) {
  std::ranges::sort(texts, [](const std::string &left, const std::string &right) {
    return left.size() != right.size() ? left.size() > right.size() : left < right;
  });
  texts.erase(std::ranges::unique(texts).begin(), texts.end());
  return texts;
}

void add(std::vector<std::string> &list, std::string text) {
  if (!text.empty()) {
    list.push_back(std::move(text));
  }
}

#ifdef _WIN32

std::string utf8_of(const std::wstring &wide) {
  return text::utf16_to_utf8(std::u16string(wide.begin(), wide.end()));
}

std::string variable(const char *name) {
  const std::wstring wide_name(name, name + std::string_view(name).size());
  std::wstring value(GetEnvironmentVariableW(wide_name.c_str(), nullptr, 0), L'\0');
  if (value.empty()) {
    return {};
  }
  value.resize(
      GetEnvironmentVariableW(wide_name.c_str(), value.data(), static_cast<DWORD>(value.size())));
  return utf8_of(value);
}

// The variable cuts a name after 15 letters; the network's name is whole.
void add_from_system(Identity &identity) {
  DWORD size = 0;
  GetComputerNameExW(ComputerNameDnsHostname, nullptr, &size);
  std::wstring name(size, L'\0');
  if (size > 0 && GetComputerNameExW(ComputerNameDnsHostname, name.data(), &size) != 0) {
    name.resize(size);
    add(identity.computers, utf8_of(name));
  }
}

#else

std::string variable(const char *name) {
  const char *value = std::getenv(name);
  return value != nullptr ? value : "";
}

void add_from_system(Identity &identity) {
  std::array<char, 256> host{};
  if (::gethostname(host.data(), host.size() - 1) == 0) {
    const std::string_view whole = host.data();
    add(identity.computers, std::string(whole));
    add(identity.computers, std::string(whole.substr(0, whole.find('.'))));
  }
  std::vector<char> buffer(16384);
  passwd entry{};
  passwd *found = nullptr;
  if (::getpwuid_r(::getuid(), &entry, buffer.data(), buffer.size(), &found) != 0 ||
      found == nullptr) {
    return;
  }
  add(identity.names, found->pw_name != nullptr ? found->pw_name : "");
  add(identity.homes, found->pw_dir != nullptr ? found->pw_dir : "");
#ifndef __ANDROID__ // whose entries carry no person's name
  const std::string_view person = found->pw_gecos != nullptr ? found->pw_gecos : "";
  add(identity.names, std::string(person.substr(0, person.find(','))));
#endif
  // A home behind a link shows under either path.
  std::error_code ec;
  for (std::size_t i = 0, count = identity.homes.size(); i < count; ++i) {
    const std::filesystem::path real = std::filesystem::canonical(identity.homes[i], ec);
    if (!ec) {
      add(identity.homes, real.string());
    }
  }
}

#endif

} // namespace

Identity this_identity() {
  Identity identity;
  // Wine hands the outer system's HOME, USER and LOGNAME on, and WINEHOMEDIR.
  for (const char *name : {"USERPROFILE", "HOME", "WINEHOMEDIR"}) {
    add(identity.homes, variable(name));
  }
  for (const char *name : {"USERNAME", "USER", "LOGNAME"}) {
    add(identity.names, variable(name));
  }
  add(identity.computers, variable("COMPUTERNAME"));
  add_from_system(identity);
  // A home folder often carries a name the account no longer has.
  for (const std::string &home : identity.homes) {
    const std::vector<std::string_view> folders = folders_of(home);
    if (folders.size() >= 2 && (text::ascii_iequals(folders[folders.size() - 2], "home") ||
                                text::ascii_iequals(folders[folders.size() - 2], "users"))) {
      add(identity.names, std::string(folders.back()));
    }
  }
  return identity;
}

std::string anonymise(std::string_view text, const Identity &identity) {
  std::string out(text);
  for (const std::string &home : longest_first(identity.homes)) {
    out = without_home(out, folders_of(home));
  }
  std::vector<std::string> names = identity.names;
  for (const std::string &name : identity.names) {
    names.push_back(text::url_encode(name));
  }
  for (const std::string &name : longest_first(std::move(names))) {
    out = without_name(out, {name, kUser});
  }
  for (const std::string &computer : longest_first(identity.computers)) {
    out = without_name(out, {computer, kComputer});
  }
  return without_accounts(out);
}

std::string anonymise(std::string_view text) {
  return anonymise(text, this_identity());
}

} // namespace lucent::privacy
