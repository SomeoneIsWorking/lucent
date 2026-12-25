#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lucent::zip {

struct ExtractionLimits {
  // Combined byte budget for the outer archive and its optional nested archive.
  std::uint64_t max_archive_bytes = 512ULL * 1024ULL * 1024ULL;
  // Combined expanded-byte budget across both archive levels.
  std::uint64_t max_extracted_bytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
  std::uint64_t max_entry_bytes = 512ULL * 1024ULL * 1024ULL;
  // Combined entry-count budget across both archive levels.
  std::size_t max_entries = 50000;
};

using FileMatcher = std::function<bool(const std::filesystem::path &)>;
using ContentMatcher = std::function<bool(std::string_view, std::span<const std::uint8_t>)>;
using ProgressCallback = std::function<void(std::uint64_t, std::uint64_t)>;

// Extract every regular file from a validated archive. The returned paths are inside destination
// and preserve their archive-relative layout. Symbolic links are made too, but not returned and
// never matched; one that could lead out of destination makes the whole archive refused, and so
// does a system that cannot make links. The caller supplies a fresh destination so it can validate
// title-specific identity and atomically accept or discard the complete preparation. File inputs
// use bounded random-access reads and streaming decompression, including on browser filesystems
// where mmap would copy the entire archive. Working buffers do not scale with archive or entry
// bytes; directory metadata remains bounded by the archive/entry-count limits.
bool extract_archive(const std::filesystem::path &archive, const std::filesystem::path &destination,
                     std::vector<std::filesystem::path> &files, std::string &error,
                     ExtractionLimits limits = {});

// Byte-input counterpart to extract_archive. Neither overload changes files or destination on
// failure. Destination must not already exist; extraction is prepared beside it and published only
// after every entry has passed structural, decompression, and CRC validation.
bool extract_archive(std::span<const std::uint8_t> archive,
                     const std::filesystem::path &destination,
                     std::vector<std::filesystem::path> &files, std::string &error,
                     ExtractionLimits limits = {});

// Read an archive that holds exactly one regular file (directories aside) into memory, decompressed
// and CRC-checked. The entry is bounded by limits.max_entry_bytes.
bool read_single_entry(std::span<const std::uint8_t> archive, std::vector<std::uint8_t> &content,
                       std::string &error, ExtractionLimits limits = {});

// Select exactly one extracted file using consumer-owned identity policy. The matcher can inspect
// file content; Lucent owns only the zero/ambiguous-match contract.
bool find_unique_file(const std::vector<std::filesystem::path> &files, const FileMatcher &matches,
                      std::filesystem::path &file, std::string &error);

// Search an outer ZIP and at most one ZIP contained directly within it. Every regular entry is
// decompressed and CRC-checked before matching. The matcher receives the archive-relative name and
// a view valid for that call, allowing title identity to be checked from content rather than
// archive layout. This span-based matcher retains a complete expanded entry (bounded by
// max_entry_bytes), plus the one nested archive when present; use extract_archive/extract_install
// when complete entry buffers are unwanted. Exactly one entry must match across both levels. On
// success, the archive level containing that entry is extracted atomically to destination and
// matched_file names the published file. Neither destination nor matched_file changes on failure.
bool extract_unique_install(const std::filesystem::path &archive,
                            const std::filesystem::path &destination, const ContentMatcher &matches,
                            std::filesystem::path &matched_file, std::string &error,
                            ExtractionLimits limits = {});
bool extract_unique_install(std::span<const std::uint8_t> archive,
                            const std::filesystem::path &destination, const ContentMatcher &matches,
                            std::filesystem::path &matched_file, std::string &error,
                            ExtractionLimits limits = {});

// Extract an install archive and locate exactly one file whose basename matches required_name.
// Paths are validated against traversal/absolute names before any output is written. The caller
// supplies a fresh destination and receives the extracted executable's path.
bool extract_install(const std::filesystem::path &archive, const std::filesystem::path &destination,
                     std::string_view required_name, std::filesystem::path &executable,
                     std::string &error, ExtractionLimits limits = {});

// Stream a validated install into a fresh destination without renaming its directory.
// The caller owns publication after checking the complete install. On failure the partial
// destination is removed; a cleanup failure is reported. Progress counts bytes actually
// written against the selected archive's declared expanded bytes, including an initial
// (0, total) and a final (total, total) notification.
bool extract_install_unpublished(const std::filesystem::path &archive,
                                 const std::filesystem::path &destination,
                                 std::string_view required_name, std::filesystem::path &executable,
                                 std::string &error, ExtractionLimits limits = {},
                                 const ProgressCallback &on_progress = {});

} // namespace lucent::zip
