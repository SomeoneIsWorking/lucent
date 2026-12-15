#include "lucent/text.h"

#include <cctype>
#include <locale>
#include <sstream>
#include <system_error>

namespace lucent::text {

namespace {
constexpr char kHex[] = "0123456789abcdef";
} // namespace

namespace {

constexpr char32_t kReplacement = 0xFFFD;

// One code point from `text` at `i`, advancing `i`; malformed input yields U+FFFD.
char32_t next_code_point(std::string_view text, std::size_t &i) {
  const auto lead = static_cast<unsigned char>(text[i++]);
  if (lead < 0x80) {
    return lead;
  }
  std::size_t extra = 0;
  char32_t point = 0;
  char32_t minimum = 0;
  if ((lead & 0xE0U) == 0xC0U) {
    extra = 1;
    point = lead & 0x1FU;
    minimum = 0x80;
  } else if ((lead & 0xF0U) == 0xE0U) {
    extra = 2;
    point = lead & 0x0FU;
    minimum = 0x800;
  } else if ((lead & 0xF8U) == 0xF0U) {
    extra = 3;
    point = lead & 0x07U;
    minimum = 0x10000;
  } else {
    return kReplacement;
  }
  for (std::size_t k = 0; k < extra; ++k) {
    if (i >= text.size() || (static_cast<unsigned char>(text[i]) & 0xC0U) != 0x80U) {
      return kReplacement;
    }
    point = (point << 6U) | (static_cast<unsigned char>(text[i++]) & 0x3FU);
  }
  if (point < minimum || point > 0x10FFFF || (point >= 0xD800 && point <= 0xDFFF)) {
    return kReplacement;
  }
  return point;
}

void append_utf8(std::string &out, char32_t point) {
  if (point < 0x80) {
    out += static_cast<char>(point);
  } else if (point < 0x800) {
    out += static_cast<char>(0xC0U | (point >> 6U));
    out += static_cast<char>(0x80U | (point & 0x3FU));
  } else if (point < 0x10000) {
    out += static_cast<char>(0xE0U | (point >> 12U));
    out += static_cast<char>(0x80U | ((point >> 6U) & 0x3FU));
    out += static_cast<char>(0x80U | (point & 0x3FU));
  } else {
    out += static_cast<char>(0xF0U | (point >> 18U));
    out += static_cast<char>(0x80U | ((point >> 12U) & 0x3FU));
    out += static_cast<char>(0x80U | ((point >> 6U) & 0x3FU));
    out += static_cast<char>(0x80U | (point & 0x3FU));
  }
}

} // namespace

std::u16string utf8_to_utf16(std::string_view text) {
  std::u16string out;
  out.reserve(text.size());
  std::size_t i = 0;
  while (i < text.size()) {
    const char32_t point = next_code_point(text, i);
    if (point >= 0x10000) {
      const char32_t v = point - 0x10000;
      out += static_cast<char16_t>(0xD800U + (v >> 10U));
      out += static_cast<char16_t>(0xDC00U + (v & 0x3FFU));
    } else {
      out += static_cast<char16_t>(point);
    }
  }
  return out;
}

std::string utf16_to_utf8(std::u16string_view text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char32_t unit = text[i];
    char32_t point = unit;
    if (unit >= 0xD800 && unit <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 &&
        text[i + 1] <= 0xDFFF) {
      point = 0x10000 + ((unit - 0xD800) << 10U) + (static_cast<char32_t>(text[i + 1]) - 0xDC00);
      ++i;
    } else if (unit >= 0xD800 && unit <= 0xDFFF) {
      point = kReplacement;
    }
    append_utf8(out, point);
  }
  return out;
}

std::string_view trim(std::string_view value) noexcept {
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) {
    value.remove_prefix(1);
  }
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())) != 0) {
    value.remove_suffix(1);
  }
  return value;
}

namespace {

template <typename Real>
std::from_chars_result parse_real(const char *first, const char *last, Real &value) {
#if defined(__cpp_lib_to_chars)
  return std::from_chars(first, last, value);
#else
  // from_chars accepts no leading space or plus sign; neither does this.
  if (first == last || std::isspace(static_cast<unsigned char>(*first)) != 0 || *first == '+') {
    return {first, std::errc::invalid_argument};
  }
  std::istringstream in{std::string{first, last}};
  in.imbue(std::locale::classic());
  Real parsed{};
  in >> parsed;
  if (in.fail()) {
    return {first, std::errc::invalid_argument};
  }
  const std::streamoff read = in.eof() ? static_cast<std::streamoff>(last - first)
                                       : static_cast<std::streamoff>(in.tellg());
  value = parsed;
  return {first + read, std::errc{}};
#endif
}

} // namespace

std::from_chars_result from_chars_real(const char *first, const char *last, double &value) {
  return parse_real(first, last, value);
}

std::from_chars_result from_chars_real(const char *first, const char *last, float &value) {
  return parse_real(first, last, value);
}

std::string json_quote(std::string_view value) {
  std::string out;
  out.reserve(value.size() + 2);
  out.push_back('"');
  for (const char c : value) {
    const auto byte = static_cast<unsigned char>(c);
    switch (c) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\t':
      out += "\\t";
      break;
    case '\r':
      out += "\\r";
      break;
    case '\b':
      out += "\\b";
      break;
    case '\f':
      out += "\\f";
      break;
    default:
      if (byte < 0x20) {
        out += "\\u00";
        out.push_back(kHex[byte >> 4U]);
        out.push_back(kHex[byte & 0x0FU]);
      } else {
        out.push_back(c);
      }
    }
  }
  out.push_back('"');
  return out;
}

std::string hex(std::span<const std::uint8_t> bytes) {
  std::string out;
  out.reserve(bytes.size() * 2);
  for (const std::uint8_t byte : bytes) {
    out.push_back(kHex[byte >> 4U]);
    out.push_back(kHex[byte & 0x0FU]);
  }
  return out;
}

std::string url_encode(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (const char each : value) {
    const auto byte = static_cast<std::uint8_t>(each);
    if (std::isalnum(byte) != 0 || each == '-' || each == '.' || each == '_' || each == '~') {
      out.push_back(each);
    } else {
      out.push_back('%');
      out.push_back(static_cast<char>(std::toupper(kHex[byte >> 4U])));
      out.push_back(static_cast<char>(std::toupper(kHex[byte & 0x0FU])));
    }
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> from_hex(std::string_view digits) {
  if (digits.size() % 2 != 0) {
    return std::nullopt;
  }
  const auto nibble = [](char digit) -> int {
    const char lower = detail::lower_ascii_byte(digit);
    if (lower >= '0' && lower <= '9') {
      return lower - '0';
    }
    if (lower >= 'a' && lower <= 'f') {
      return lower - 'a' + 10;
    }
    return -1;
  };
  std::vector<std::uint8_t> bytes;
  bytes.reserve(digits.size() / 2);
  for (std::size_t at = 0; at < digits.size(); at += 2) {
    const int high = nibble(digits[at]);
    const int low = nibble(digits[at + 1]);
    if (high < 0 || low < 0) {
      return std::nullopt;
    }
    bytes.push_back(static_cast<std::uint8_t>((high << 4) | low));
  }
  return bytes;
}

std::string counted(std::size_t count, std::string_view one, std::string_view many) {
  std::string out = std::to_string(count);
  out += ' ';
  out += count == 1 ? one : many;
  return out;
}

std::string counted(std::size_t count, std::string_view one) {
  return counted(count, one, std::string{one} + "s");
}

} // namespace lucent::text
