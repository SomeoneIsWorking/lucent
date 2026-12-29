// Archives with ZIP64 records, which archivers write for any large archive. These are small: the
// records' layout does not depend on the archive's size.
#include "lucent/zip.h"
#include "test_environment.h"
#include "zip_fixture.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace zip_test;

namespace {
int checks = 0, failures = 0;

void check(bool passed, std::string_view what) {
  ++checks;
  if (!passed) {
    ++failures;
    std::cerr << "FAIL: " << what << '\n';
  }
}

constexpr unsigned kElsewhere = 0xffffffff;
constexpr std::string_view kName = "Install/XMen2.exe";
constexpr std::string_view kContent = "not a game";

void u64(std::vector<unsigned char> &bytes, std::uint64_t value) {
  u32(bytes, static_cast<unsigned>(value));
  u32(bytes, static_cast<unsigned>(value >> 32u));
}

// What one archive does differently from a correct one.
struct Shape {
  // The entry's sizes and offset stand in its extra fields, not in its headers.
  bool entry_values_elsewhere = false;
  // The end record's values stand only in the ZIP64 record.
  bool end_values_elsewhere = false;
  bool extra_field = true;
  std::uint64_t locator_error = 0;
  std::uint64_t size_error = 0;
  std::uint64_t count = 1;
  unsigned end_count = 1;
};

void name_and_extra(std::vector<unsigned char> &bytes, const std::vector<unsigned char> &extra) {
  bytes.insert(bytes.end(), kName.begin(), kName.end());
  bytes.insert(bytes.end(), extra.begin(), extra.end());
}

std::vector<unsigned char> zip64_archive(const Shape &shape) {
  const unsigned size = kContent.size();
  const unsigned header_size = shape.entry_values_elsewhere ? kElsewhere : size;
  const unsigned crc = crc32(0, reinterpret_cast<const Bytef *>(kContent.data()), size);
  std::vector<unsigned char> local_extra;
  std::vector<unsigned char> central_extra;
  if (shape.entry_values_elsewhere && shape.extra_field) {
    u16(local_extra, 1);
    u16(local_extra, 16);
    u64(local_extra, size);
    u64(local_extra, size);
    // Another archiver's field comes first.
    u16(central_extra, 0x5455);
    u16(central_extra, 1);
    central_extra.push_back(0);
    u16(central_extra, 1);
    u16(central_extra, 24);
    u64(central_extra, size);
    u64(central_extra, size);
    u64(central_extra, 0);
  }

  std::vector<unsigned char> archive;
  u32(archive, 0x04034b50);
  u16(archive, 45);
  u16(archive, 0);
  u16(archive, 0);
  u32(archive, 0);
  u32(archive, crc);
  u32(archive, header_size);
  u32(archive, header_size);
  u16(archive, kName.size());
  u16(archive, local_extra.size());
  name_and_extra(archive, local_extra);
  archive.insert(archive.end(), kContent.begin(), kContent.end());

  const std::uint64_t central_offset = archive.size();
  u32(archive, 0x02014b50);
  u16(archive, 45);
  u16(archive, 45);
  u16(archive, 0);
  u16(archive, 0);
  u32(archive, 0);
  u32(archive, crc);
  u32(archive, header_size);
  u32(archive, header_size);
  u16(archive, kName.size());
  u16(archive, central_extra.size());
  u16(archive, 0);
  u16(archive, 0);
  u16(archive, 0);
  u32(archive, 0);
  u32(archive, shape.entry_values_elsewhere ? kElsewhere : 0);
  name_and_extra(archive, central_extra);

  const std::uint64_t record_offset = archive.size();
  const std::uint64_t central_size = record_offset - central_offset;
  u32(archive, 0x06064b50);
  u64(archive, 44);
  u16(archive, 45);
  u16(archive, 45);
  u32(archive, 0);
  u32(archive, 0);
  u64(archive, shape.count);
  u64(archive, shape.count);
  u64(archive, central_size + shape.size_error);
  u64(archive, central_offset);

  u32(archive, 0x07064b50);
  u32(archive, 0);
  u64(archive, record_offset + shape.locator_error);
  u32(archive, 1);

  u32(archive, 0x06054b50);
  u16(archive, 0);
  u16(archive, 0);
  u16(archive, shape.end_values_elsewhere ? 0xffff : shape.end_count);
  u16(archive, shape.end_values_elsewhere ? 0xffff : shape.end_count);
  u32(archive, shape.end_values_elsewhere ? kElsewhere : static_cast<unsigned>(central_size));
  u32(archive, shape.end_values_elsewhere ? kElsewhere : static_cast<unsigned>(central_offset));
  u16(archive, 0);
  return archive;
}

// The unpacked file's content, or the reason of the refusal.
std::string unpack(const Shape &shape) {
  const std::filesystem::path path = "zip64-test.zip";
  const std::filesystem::path destination = "zip64-test-output";
  const std::vector<unsigned char> bytes = zip64_archive(shape);
  {
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
  }
  std::vector<std::filesystem::path> files;
  std::string result;
  if (lucent::zip::extract_archive(path, destination, files, result) && files.size() == 1) {
    std::ifstream input(files[0], std::ios::binary);
    result.assign(std::istreambuf_iterator<char>(input), {});
  }
  std::filesystem::remove_all(destination);
  std::filesystem::remove(path);
  return result;
}

void refused(const Shape &shape, std::string_view reason, std::string_view what) {
  const std::string result = unpack(shape);
  check(result.find(reason) != std::string::npos, what);
}
} // namespace

int main() {
  return lucent::test::run_main([] {
    check(unpack({}) == kContent, "a ZIP64 end record beside complete older records is read");
    check(unpack({.end_values_elsewhere = true}) == kContent,
          "the directory's place is taken from the ZIP64 end record");
    check(unpack({.entry_values_elsewhere = true, .end_values_elsewhere = true}) == kContent,
          "an entry's sizes and offset are taken from its ZIP64 field");
    refused({.entry_values_elsewhere = true, .extra_field = false}, "no valid ZIP64 sizes",
            "an entry without its ZIP64 field is refused");
    refused({.locator_error = 1}, "ZIP64 end record is invalid",
            "a locator that misses the end record is refused");
    refused({.locator_error = ~std::uint64_t{0} / 2}, "ZIP64 end record is invalid",
            "a locator that points past the archive is refused");
    refused({.end_values_elsewhere = true, .size_error = 1}, "truncated",
            "a directory that does not reach its end record is refused");
    refused({.end_count = 2}, "end records disagree", "end records that disagree are refused");
    refused({.end_values_elsewhere = true, .count = 2}, "directory entry is invalid",
            "a count above the directory's entries is refused");
    refused({.end_values_elsewhere = true, .count = ~std::uint64_t{0}}, "entry-count limit",
            "a count above the limit is refused");
    std::cout << "zip64: " << checks - failures << '/' << checks << " checks passed\n";
    return failures ? 1 : 0;
  });
}
