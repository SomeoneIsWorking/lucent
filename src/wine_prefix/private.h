// What the units of `lucent::wine_prefix` share.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace lucent::wine_prefix {

// Renames `folder` to `<folder>.before-joined`, or with a number when that is there.
void set_aside(const std::filesystem::path &folder);

// Copies from `outside` what games wrote there instead of to `inside`: for each folder under
// `inside` that holds files, the files of the same folder under `outside` that `inside` lacks or
// has older. An older one is kept as `merge_files` keeps it, and `outside` does not change.
void copy_newer_files(const std::filesystem::path &outside, const std::filesystem::path &inside,
                      std::string_view origin);

std::string read_whole(const std::filesystem::path &path);

} // namespace lucent::wine_prefix
