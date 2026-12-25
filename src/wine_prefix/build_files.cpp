#include "lucent/wine_prefix.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace lucent::wine_prefix {

namespace fs = std::filesystem;

namespace {

// The build's folder as `wine` is given, and where a link leads.
std::vector<fs::path> build_folders(const fs::path &wine) {
  std::error_code error;
  std::vector<fs::path> folders{wine.parent_path().parent_path()};
  const fs::path real = fs::canonical(wine, error);
  if (!error && real != wine) {
    folders.push_back(real.parent_path().parent_path());
  }
  return folders;
}

// The little-endian number at `offset`; 0 past the file's end.
template <std::size_t Bytes> std::uint32_t number_at(std::ifstream &file, std::streamoff offset) {
  constexpr unsigned kByte = 8;
  std::array<char, Bytes> bytes{};
  file.seekg(offset);
  if (!file.read(bytes.data(), bytes.size())) {
    return 0;
  }
  std::uint32_t number = 0;
  for (std::size_t i = Bytes; i-- > 0;) {
    number = (number << kByte) | static_cast<unsigned char>(bytes[i]);
  }
  return number;
}

constexpr std::streamoff kHeaderOffsetField = 0x3c;
constexpr std::uint32_t kPeSignature = 0x00004550;
constexpr std::streamoff kMachineField = 4;
constexpr std::uint32_t kArm64Machine = 0xaa64;
constexpr std::uint32_t kX64Machine = 0x8664;

} // namespace

fs::path builtin_file(const fs::path &wine, const std::string &processor, const std::string &name) {
  std::error_code error;
  for (const fs::path &build : build_folders(wine)) {
    // The last two are Fedora's.
    for (const char *lib : {"lib", "lib64", "lib64/wine-wow64", "lib/wine-wow64"}) {
      fs::path file = build / lib / "wine" / (processor + "-windows") / name;
      if (fs::is_regular_file(file, error)) {
        return file;
      }
    }
  }
  return {};
}

std::string processor_of(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  const std::streamoff pe = number_at<4>(file, kHeaderOffsetField);
  if (pe == 0 || number_at<4>(file, pe) != kPeSignature) {
    return {};
  }
  const std::uint32_t machine = number_at<2>(file, pe + kMachineField);
  if (machine == kArm64Machine) {
    return "arm64";
  }
  return machine == kX64Machine ? "x86_64" : "";
}

} // namespace lucent::wine_prefix
