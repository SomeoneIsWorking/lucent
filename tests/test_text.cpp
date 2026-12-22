#include <lucent/text.h>
#include "test_environment.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

int main() {
  return lucent::test::run_main([] {
    int failures = 0;
    if (lucent::text::ascii_lower("Game.EXE 09") != "game.exe 09") {
      std::cerr << "ASCII lowercase changed the expected letters\n";
      ++failures;
    }
    if (lucent::text::ascii_lower(std::string("\xC4Z", 2)) != std::string("\xC4z", 2)) {
      std::cerr << "ASCII lowercase changed a non-ASCII byte\n";
      ++failures;
    }
    if (!lucent::text::ascii_iequals("Game.EXE", "game.exe")) {
      std::cerr << "ASCII case-insensitive comparison missed equal names\n";
      ++failures;
    }
    if (lucent::text::ascii_iequals("game.exe", "game.exe.bak") ||
        lucent::text::ascii_iequals(std::string("\xC4", 1), std::string("\xE4", 1))) {
      std::cerr << "ASCII case-insensitive comparison accepted unequal names\n";
      ++failures;
    }
    if (lucent::text::counted(1, "game") != "1 game" ||
        lucent::text::counted(0, "game") != "0 games" ||
        lucent::text::counted(2, "custom setting") != "2 custom settings" ||
        lucent::text::counted(3, "Steam shortcut", "Steam shortcuts") != "3 Steam shortcuts") {
      std::cerr << "counted named the wrong number of things\n";
      ++failures;
    }
    if (lucent::text::utf8(std::filesystem::path(u8"D\u00fcmps/Zelda 3D.cci")) !=
        "D\xC3\xBCmps/Zelda 3D.cci") {
      std::cerr << "utf8 changed a path's bytes\n";
      ++failures;
    }
    if (lucent::text::utf8_to_utf16("D\xC3\xBCmps \xF0\x9F\x8E\xAE") != u"D\u00fcmps \U0001F3AE" ||
        lucent::text::utf16_to_utf8(u"D\u00fcmps \U0001F3AE") != "D\xC3\xBCmps \xF0\x9F\x8E\xAE") {
      std::cerr << "UTF-8 and UTF-16 did not convert into each other\n";
      ++failures;
    }
    if (lucent::text::utf8_to_utf16("a\xC3") != u"a\uFFFD" ||
        lucent::text::utf8_to_utf16("\xED\xA0\x80") != u"\uFFFD" ||
        lucent::text::utf16_to_utf8(std::u16string(1, u'\xD800')) != "\xEF\xBF\xBD") {
      std::cerr << "malformed UTF-8 or an unpaired surrogate did not become U+FFFD\n";
      ++failures;
    }
    const std::string percent = "42.5% done";
    double real = 0.0;
    const auto [end, error] =
        lucent::text::from_chars_real(percent.data(), percent.data() + percent.size(), real);
    if (error != std::errc{} || real != 42.5 || end != percent.data() + 4) {
      std::cerr << "from_chars_real misread a number followed by text\n";
      ++failures;
    }
    const std::string whole = "0.25";
    float small = 0.0f;
    const auto parsed =
        lucent::text::from_chars_real(whole.data(), whole.data() + whole.size(), small);
    if (parsed.ec != std::errc{} || small != 0.25f || parsed.ptr != whole.data() + whole.size()) {
      std::cerr << "from_chars_real misread a whole real\n";
      ++failures;
    }
    const std::string word = "x1";
    if (lucent::text::from_chars_real(word.data(), word.data() + word.size(), real).ec ==
        std::errc{}) {
      std::cerr << "from_chars_real accepted a word\n";
      ++failures;
    }
    const std::vector<std::uint8_t> bytes{0x00, 0x7F, 0xA5, 0xFF};
    if (lucent::text::hex(bytes) != "007fa5ff" || lucent::text::from_hex("007FA5ff") != bytes ||
        lucent::text::from_hex("abc") || lucent::text::from_hex("zz")) {
      std::cerr << "hex and from_hex disagree with the bytes\n";
      ++failures;
    }
    if (lucent::text::url_encode("\"expires_at\" a/b~c.d-e_f\xff") !=
        "%22expires_at%22%20a%2Fb~c.d-e_f%FF") {
      std::cerr << "url_encode keeps only unreserved bytes\n";
      ++failures;
    }
    return failures == 0 ? 0 : 1;
  });
}
