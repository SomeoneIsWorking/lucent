#include "zip_directory.h"

#include "lucent/text.h"

#include <algorithm>
#include <array>
#include <limits>
#include <unordered_set>

namespace lucent::zip::detail {
std::uint16_t u16(ByteView bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(static_cast<unsigned>(bytes[offset]) |
                                    (static_cast<unsigned>(bytes[offset + 1]) << 8U));
}

std::uint32_t u32(ByteView bytes, std::size_t offset) {
  return static_cast<std::uint32_t>(bytes[offset]) |
         (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
         (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
         (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

std::uint64_t u64(ByteView bytes, std::size_t offset) {
  return u32(bytes, offset) | (static_cast<std::uint64_t>(u32(bytes, offset + 4)) << 32U);
}

bool has(ByteView bytes, std::size_t offset, std::size_t length) {
  return offset <= bytes.size() && length <= bytes.size() - offset;
}

bool equal_name(std::string_view left, std::string_view right) {
  return lucent::text::ascii_iequals(left, right);
}

bool safe_name(std::string_view name) {
  if (name.empty() || name.front() == '/' || name.find('\\') != std::string_view::npos ||
      name.find('\0') != std::string_view::npos) {
    return false;
  }
  std::size_t start = 0;
  while (start < name.size()) {
    const std::size_t end = name.find('/', start);
    const std::string_view part =
        name.substr(start, end == std::string_view::npos ? name.size() - start : end - start);
    if (part.empty() || part == "." || part == ".." || part.find(':') != std::string_view::npos ||
        part.back() == '.' || part.back() == ' ') {
      return false;
    }
    const std::size_t extension = part.find('.');
    std::string stem = lucent::text::ascii_lower(part.substr(0, extension));
    const bool numbered_device = stem.size() == 4 &&
                                 (stem.starts_with("com") || stem.starts_with("lpt")) &&
                                 stem[3] >= '1' && stem[3] <= '9';
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || numbered_device) {
      return false;
    }
    if (end == std::string_view::npos) {
      break;
    }
    start = end + 1;
  }
  return name.back() != '/';
}

// The upper half of a Unix archiver's external attributes is the file's mode.
bool is_link(const std::array<std::uint8_t, 46> &header) {
  constexpr unsigned kUnix = 3;
  constexpr unsigned kMac = 19;
  constexpr std::uint32_t kTypeMask = 0170000;
  constexpr std::uint32_t kLinkType = 0120000;
  const unsigned host = static_cast<unsigned>(u16(header, 4)) >> 8U;
  return (host == kUnix || host == kMac) && ((u32(header, 38) >> 16U) & kTypeMask) == kLinkType;
}

std::string normalized_name(std::string_view name) {
  if (!name.empty() && name.back() == '/') {
    name.remove_suffix(1);
  }
  return lucent::text::ascii_lower(name);
}

bool reserve_budget(std::uint64_t amount, std::uint64_t limit, std::uint64_t &used,
                    std::string_view error_message, std::string &error) {
  if (used > limit || amount > limit - used) {
    error = error_message;
    return false;
  }
  used += amount;
  return true;
}

bool validate_file_directory_shapes(const std::vector<Entry> &archive_entries, std::string &error) {
  std::unordered_set<std::string> files;
  for (const Entry &entry : archive_entries) {
    if (entry.name.back() != '/') {
      files.insert(normalized_name(entry.name));
    }
  }
  for (const std::string &file : files) {
    std::size_t separator = file.find('/');
    while (separator != std::string::npos) {
      if (files.contains(file.substr(0, separator))) {
        error = "archive path is both a file and a parent directory";
        return false;
      }
      separator = file.find('/', separator + 1);
    }
  }
  return true;
}

// A field of the older layout holds this when its value stands in the ZIP64 record instead.
constexpr std::uint16_t kElsewhere16 = std::numeric_limits<std::uint16_t>::max();
constexpr std::uint32_t kElsewhere32 = std::numeric_limits<std::uint32_t>::max();

struct Directory {
  std::uint64_t offset = 0;
  std::uint64_t size = 0;
  std::uint64_t count = 0;
};

// Reads the ZIP64 end record that `locator` points to. The record stands between the central
// directory and the locator. Many archivers write one for any large archive, needed or not.
bool read_zip64_end(ArchiveReader &archive, ByteView locator, std::uint64_t locator_offset,
                    ByteView end, Directory &directory, std::string &error) {
  constexpr std::uint32_t record_signature = 0x06064b50;
  // The record's own size leaves out its signature and the size field.
  constexpr std::uint64_t uncounted_bytes = 12;
  std::array<std::uint8_t, 56> record{};
  const std::uint64_t record_offset = u64(locator, 8);
  if (u32(locator, 4) != 0 || u32(locator, 16) > 1) {
    error = "multi-disk archives are not supported";
    return false;
  }
  if (record_offset > locator_offset || record.size() > locator_offset - record_offset) {
    error = "archive ZIP64 end record is invalid";
    return false;
  }
  if (!archive.read(record_offset, record, error)) {
    return false;
  }
  if (u32(record, 0) != record_signature ||
      u64(record, 4) != locator_offset - record_offset - uncounted_bytes) {
    error = "archive ZIP64 end record is invalid";
    return false;
  }
  directory = {.offset = u64(record, 48), .size = u64(record, 40), .count = u64(record, 32)};
  if (u32(record, 16) != 0 || u32(record, 20) != 0 || u64(record, 24) != directory.count) {
    error = "multi-disk archives are not supported";
    return false;
  }
  const auto agrees = [](std::uint64_t older, std::uint64_t elsewhere, std::uint64_t value) {
    return older == elsewhere || older == value;
  };
  if (!agrees(u16(end, 10), kElsewhere16, directory.count) ||
      !agrees(u32(end, 12), kElsewhere32, directory.size) ||
      !agrees(u32(end, 16), kElsewhere32, directory.offset)) {
    error = "archive end records disagree";
    return false;
  }
  if (directory.offset > record_offset || directory.size != record_offset - directory.offset) {
    error = "archive central directory is truncated";
    return false;
  }
  return true;
}

bool find_directory(ArchiveReader &archive, Directory &directory, std::string &error) {
  constexpr std::uint32_t end_signature = 0x06054b50;
  constexpr std::uint32_t locator_signature = 0x07064b50;
  constexpr std::size_t locator_size = 20;
  const auto tail_size =
      static_cast<std::size_t>(std::min<std::uint64_t>(archive.size(), locator_size + 22 + 0xffff));
  const std::uint64_t tail_offset = archive.size() - tail_size;
  Bytes tail(tail_size);
  if (!archive.read(tail_offset, tail, error)) {
    return false;
  }
  ByteView bytes{tail};
  std::size_t end = std::string::npos;
  for (std::size_t offset = bytes.size(); offset-- > 0;) {
    if (has(bytes, offset, 4) && u32(bytes, offset) == end_signature) {
      end = offset;
      break;
    }
  }
  if (end == std::string::npos || !has(bytes, end, 22)) {
    error = "archive has no valid end record";
    return false;
  }
  if (!has(bytes, end, 22 + u16(bytes, end + 20))) {
    error = "archive end record is truncated";
    return false;
  }
  if (end >= locator_size && u32(bytes, end - locator_size) == locator_signature) {
    const std::size_t locator = end - locator_size;
    return read_zip64_end(archive, bytes.subspan(locator, locator_size), tail_offset + locator,
                          bytes.subspan(end), directory, error);
  }
  if (u16(bytes, end + 4) != 0 || u16(bytes, end + 6) != 0 ||
      u32(bytes, end + 16) > archive.size()) {
    error = "multi-disk archives are not supported";
    return false;
  }
  directory = {
      .offset = u32(bytes, end + 16), .size = u32(bytes, end + 12), .count = u16(bytes, end + 10)};
  const std::uint64_t end_offset = tail_offset + end;
  if (u16(bytes, end + 8) != directory.count || directory.offset > end_offset ||
      directory.size != end_offset - directory.offset) {
    error = "archive central directory is truncated";
    return false;
  }
  return true;
}

// The sizes and offset of an entry, whose header holds them only when they fit its 32 bits. The
// others follow in this order in the ZIP64 extra field.
bool read_zip64_values(ByteView extra, std::span<std::uint64_t *const> elsewhere) {
  constexpr std::uint16_t zip64_field = 0x0001;
  if (elsewhere.empty()) {
    return true;
  }
  std::size_t offset = 0;
  while (has(extra, offset, 4)) {
    const std::size_t size = u16(extra, offset + 2);
    offset += 4;
    if (!has(extra, offset, size)) {
      return false;
    }
    if (u16(extra, offset - 4) == zip64_field) {
      if (size < elsewhere.size() * 8) {
        return false;
      }
      for (std::uint64_t *value : elsewhere) {
        *value = u64(extra, offset);
        offset += 8;
      }
      return true;
    }
    offset += size;
  }
  return false;
}

bool read_zip64_entry(ByteView extra, Entry &entry) {
  std::array<std::uint64_t *, 3> elsewhere{};
  std::size_t count = 0;
  for (std::uint64_t *value :
       {&entry.uncompressed_size, &entry.compressed_size, &entry.local_offset}) {
    if (*value == kElsewhere32) {
      elsewhere[count++] = value;
    }
  }
  return read_zip64_values(extra, std::span(elsewhere).first(count));
}

bool entries(ArchiveReader &archive, std::vector<Entry> &out, const ExtractionLimits &limits,
             Budget &budget, std::string &error) {
  if (!reserve_budget(archive.size(), limits.max_archive_bytes, budget.archive_bytes,
                      "archives exceed the combined compressed byte limit", error)) {
    return false;
  }
  constexpr std::uint32_t entry_signature = 0x02014b50;
  Directory directory_place;
  if (!find_directory(archive, directory_place, error)) {
    return false;
  }
  const auto [central_offset, central_size, count] = directory_place;
  if (budget.entries > limits.max_entries || count > limits.max_entries - budget.entries) {
    error = "archives exceed the combined entry-count limit";
    return false;
  }
  budget.entries += static_cast<std::size_t>(count);

  // A game install can have thousands of entries. Read ordinary central
  // directories once instead of issuing a backing-store seek for every header
  // and name. Larger directories retain the bounded streaming path.
  constexpr std::uint64_t buffered_directory_limit = 16ULL * 1024ULL * 1024ULL;
  Bytes buffered_directory;
  if (central_size <= buffered_directory_limit && central_size != 0) {
    buffered_directory.resize(static_cast<std::size_t>(central_size));
    if (!archive.read(central_offset, buffered_directory, error)) {
      return false;
    }
  }
  const auto read_directory = [&](std::uint64_t offset, std::span<std::uint8_t> output) {
    if (buffered_directory.empty()) {
      return archive.read(offset, output, error);
    }
    const auto start = static_cast<std::size_t>(offset - central_offset);
    std::copy_n(buffered_directory.begin() + static_cast<std::ptrdiff_t>(start), output.size(),
                output.begin());
    return true;
  };

  std::uint64_t offset = central_offset;
  const std::uint64_t central_end = central_offset + central_size;
  std::unordered_set<std::string> names;
  for (std::uint64_t index = 0; index < count; ++index) {
    std::array<std::uint8_t, 46> header{};
    if (offset > central_end || header.size() > central_end - offset ||
        !archive.contains(offset, header.size())) {
      error = "archive central directory entry is invalid";
      return false;
    }
    if (!read_directory(offset, header)) {
      return false;
    }
    if (u32(header, 0) != entry_signature) {
      error = "archive central directory entry is invalid";
      return false;
    }
    const std::size_t name_size = u16(header, 28);
    const std::size_t extra_size = u16(header, 30);
    const std::size_t comment_size = u16(header, 32);
    const std::size_t record_size = 46 + name_size + extra_size + comment_size;
    if (!archive.contains(offset, record_size) || record_size > central_end - offset) {
      error = "archive central directory entry is truncated";
      return false;
    }
    Bytes name(name_size);
    if (!read_directory(offset + 46, name)) {
      return false;
    }
    Entry entry;
    entry.name.assign(name.begin(), name.end());
    entry.flags = u16(header, 8);
    entry.method = u16(header, 10);
    entry.crc = u32(header, 16);
    entry.compressed_size = u32(header, 20);
    entry.uncompressed_size = u32(header, 24);
    entry.local_offset = u32(header, 42);
    entry.link = is_link(header);
    Bytes extra(extra_size);
    if (!read_directory(offset + 46 + name_size, extra)) {
      return false;
    }
    if (!read_zip64_entry(extra, entry)) {
      error = "archive entry has no valid ZIP64 sizes";
      return false;
    }
    if (entry.uncompressed_size > limits.max_entry_bytes) {
      error = "archive entry exceeds the expanded byte limit";
      return false;
    }
    if (!reserve_budget(entry.uncompressed_size, limits.max_extracted_bytes, budget.extracted_bytes,
                        "archive exceeds the total expanded byte limit across archive levels",
                        error)) {
      return false;
    }
    const bool directory = !entry.name.empty() && entry.name.back() == '/';
    const std::string_view checked_name =
        directory ? std::string_view(entry.name).substr(0, entry.name.size() - 1)
                  : std::string_view(entry.name);
    if (!safe_name(checked_name)) {
      error = "archive contains an unsafe path";
      return false;
    }
    if (directory && entry.link) {
      error = "archive contains a link that is also a directory";
      return false;
    }
    if (!names.insert(normalized_name(entry.name)).second) {
      error = "archive contains duplicate output paths";
      return false;
    }
    out.push_back(std::move(entry));
    offset += record_size;
  }
  if (offset != central_end) {
    error = "archive central directory size does not match its entries";
    return false;
  }
  return validate_file_directory_shapes(out, error);
}

bool local_data_offset(ArchiveReader &archive, const Entry &entry, std::uint64_t &data_offset,
                       std::string &error) {
  std::array<std::uint8_t, 30> header{};
  if (!archive.contains(entry.local_offset, header.size())) {
    error = "archive local entry is invalid";
    return false;
  }
  if (!archive.read(entry.local_offset, header, error)) {
    return false;
  }
  if (u32(header, 0) != 0x04034b50) {
    error = "archive local entry is invalid";
    return false;
  }
  const std::uint16_t local_flags = u16(header, 6);
  const std::size_t name_size = u16(header, 26);
  const std::size_t extra_size = u16(header, 28);
  const std::uint64_t name_offset = entry.local_offset + 30;
  data_offset = name_offset + name_size + extra_size;
  if (!archive.contains(name_offset, name_size + extra_size)) {
    error = "archive local entry disagrees with its central directory";
    return false;
  }
  Bytes name(name_size);
  if (!archive.read(name_offset, name, error)) {
    return false;
  }
  Bytes extra(extra_size);
  if (!archive.read(name_offset + name_size, extra, error)) {
    return false;
  }
  Entry local;
  local.compressed_size = u32(header, 18);
  local.uncompressed_size = u32(header, 22);
  if (!read_zip64_entry(extra, local)) {
    error = "archive entry has no valid ZIP64 sizes";
    return false;
  }
  const bool descriptor = (entry.flags & 8U) != 0;
  const auto agrees_or_descriptor_zero = [descriptor](std::uint64_t in_local,
                                                      std::uint64_t central) {
    return in_local == central || (descriptor && in_local == 0);
  };
  if (!std::equal(name.begin(), name.end(), entry.name.begin(), entry.name.end()) ||
      local_flags != entry.flags || u16(header, 8) != entry.method ||
      !agrees_or_descriptor_zero(u32(header, 14), entry.crc) ||
      !agrees_or_descriptor_zero(local.compressed_size, entry.compressed_size) ||
      !agrees_or_descriptor_zero(local.uncompressed_size, entry.uncompressed_size)) {
    error = "archive local entry disagrees with its central directory";
    return false;
  }
  if (!archive.contains(data_offset, entry.compressed_size)) {
    error = "archive entry data is truncated";
    return false;
  }
  return true;
}
} // namespace lucent::zip::detail
