#include "lucent/platform.h"
#include "lucent/platform_c.h"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace lucent::platform {
namespace {

std::mutex override_mutex;
std::filesystem::path app_private_directory;

/// A name one folder can carry: letters, digits, `-`, `_`, `.`, and spaces between words (macOS
/// and Windows name an application's folders as the player reads it, "Painted Wall").
bool valid_application_name(std::string_view name) {
  if (name.empty() || name == "." || name == ".." || name.front() == ' ' || name.back() == ' ') {
    return false;
  }
  for (char character : name) {
    if (!(character == '-' || character == '_' || character == '.' || character == ' ' ||
          (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
          (character >= '0' && character <= '9'))) {
      return false;
    }
  }
  return true;
}

std::optional<std::filesystem::path> child_directory(std::string_view base, std::string_view name) {
  if (base.empty() || !valid_application_name(name)) {
    return std::nullopt;
  }
  std::filesystem::path root{base};
  if (!root.is_absolute()) {
    return std::nullopt;
  }
  return root / std::filesystem::path{name};
}

std::string environment_value(const char *name) {
#ifdef _WIN32
  char *value = nullptr;
  std::size_t length = 0;
  if (_dupenv_s(&value, &length, name) != 0) {
    return {};
  }
  std::string result = value ? value : "";
  std::free(value);
  return result;
#else
  const char *value = std::getenv(name);
  return value ? value : "";
#endif
}

} // namespace

std::optional<std::filesystem::path> resolve_user_data_directory(std::string_view application_name,
                                                                 Environment environment) {
#if defined(__ANDROID__)
  (void)application_name;
  (void)environment;
  return std::nullopt;
#elif defined(_WIN32)
  if (auto directory = child_directory(environment.appdata, application_name)) {
    return directory;
  }
  return child_directory(environment.home, application_name);
#elif defined(__APPLE__)
  if (auto home = child_directory(environment.home, "Library")) {
    return child_directory(home->string() + "/Application Support", application_name);
  }
  return std::nullopt;
#else
  if (auto directory = child_directory(environment.xdg_config_home, application_name)) {
    return directory;
  }
  if (auto config = child_directory(environment.home, ".config")) {
    return child_directory(config->string(), application_name);
  }
  return std::nullopt;
#endif
}

std::optional<std::filesystem::path> resolve_data_directory(std::string_view application_name,
                                                            Environment environment) {
#if defined(__ANDROID__)
  (void)application_name;
  (void)environment;
  return std::nullopt;
#elif defined(_WIN32) || defined(__APPLE__)
  return resolve_user_data_directory(application_name, environment);
#else
  if (auto directory = child_directory(environment.xdg_data_home, application_name)) {
    return directory;
  }
  if (auto share = child_directory(environment.home, ".local")) {
    return child_directory(share->string() + "/share", application_name);
  }
  return std::nullopt;
#endif
}

std::optional<std::filesystem::path> resolve_cache_directory(std::string_view application_name,
                                                             Environment environment) {
#if defined(__ANDROID__)
  (void)application_name;
  (void)environment;
  return std::nullopt;
#elif defined(_WIN32)
  if (auto directory = child_directory(environment.local_appdata, application_name)) {
    return *directory / "cache";
  }
  return std::nullopt;
#elif defined(__APPLE__)
  if (auto library = child_directory(environment.home, "Library")) {
    return child_directory(library->string() + "/Caches", application_name);
  }
  return std::nullopt;
#else
  if (auto directory = child_directory(environment.xdg_cache_home, application_name)) {
    return directory;
  }
  if (auto cache = child_directory(environment.home, ".cache")) {
    return child_directory(cache->string(), application_name);
  }
  return std::nullopt;
#endif
}

std::optional<std::filesystem::path> resolve_state_directory(std::string_view application_name,
                                                             Environment environment) {
#if defined(__ANDROID__)
  (void)application_name;
  (void)environment;
  return std::nullopt;
#elif defined(_WIN32)
  if (auto directory = child_directory(environment.local_appdata, application_name)) {
    return *directory / "state";
  }
  return std::nullopt;
#elif defined(__APPLE__)
  if (auto library = child_directory(environment.home, "Library")) {
    return child_directory(library->string() + "/Logs", application_name);
  }
  return std::nullopt;
#else
  if (auto directory = child_directory(environment.xdg_state_home, application_name)) {
    return directory;
  }
  if (auto local = child_directory(environment.home, ".local")) {
    return child_directory(local->string() + "/state", application_name);
  }
  return std::nullopt;
#endif
}

std::optional<std::filesystem::path> resolve_runtime_directory(std::string_view application_name,
                                                               Environment environment) {
#if defined(__ANDROID__)
  (void)application_name;
  (void)environment;
  return std::nullopt;
#elif defined(_WIN32)
  if (auto temp = child_directory(environment.local_appdata, "Temp")) {
    return child_directory(temp->string(), application_name);
  }
  return std::nullopt;
#elif defined(__APPLE__)
  return child_directory(environment.tmpdir, application_name);
#else
  if (auto directory = child_directory(environment.xdg_runtime_dir, application_name)) {
    return directory;
  }
  // pam_systemd's default when the session did not export XDG_RUNTIME_DIR.
  return child_directory("/run/user/" + std::to_string(::getuid()), application_name);
#endif
}

std::optional<std::filesystem::path> user_data_directory(std::string_view application_name) {
  {
    std::lock_guard lock{override_mutex};
    if (!app_private_directory.empty()) {
      return child_directory(app_private_directory.string(), application_name);
    }
  }
  std::string home = environment_value("HOME");
  std::string config_home = environment_value("XDG_CONFIG_HOME");
  std::string appdata = environment_value("APPDATA");
  Environment environment{};
  environment.home = home;
  environment.xdg_config_home = config_home;
  environment.appdata = appdata;
  return resolve_user_data_directory(application_name, environment);
}

bool set_user_data_directory(std::filesystem::path directory) {
  if (!directory.empty() && !directory.is_absolute()) {
    return false;
  }
  std::lock_guard lock{override_mutex};
  app_private_directory = std::move(directory);
  return true;
}

bool ensure_user_data_directory(const std::filesystem::path &directory, std::string &error) {
  if (directory.empty() || !directory.is_absolute()) {
    error = "directory must be an absolute path";
    return false;
  }
  std::error_code status;
  if (std::filesystem::exists(directory, status)) {
    if (status || !std::filesystem::is_directory(directory, status)) {
      error = status ? status.message() : "path exists but is not a directory";
      return false;
    }
  } else if (!std::filesystem::create_directories(directory, status) && status) {
    error = status.message();
    return false;
  }
#ifndef _WIN32
  if (::chmod(directory.c_str(), 0700) != 0) {
    error = "could not apply private directory permissions";
    return false;
  }
#endif
  return true;
}

bool write_file_atomically(const std::filesystem::path &path, std::string_view bytes,
                           std::string &error) {
  std::filesystem::path temporary = path;
  temporary += ".tmp";
#ifdef _WIN32
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out) {
      error = "could not write " + temporary.string();
      return false;
    }
  }
  if (MoveFileExW(temporary.c_str(), path.c_str(),
                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
    error = "could not replace " + path.string();
    return false;
  }
#else
  int descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (descriptor < 0) {
    error = "could not create " + temporary.string();
    return false;
  }
  std::size_t written = 0;
  while (written < bytes.size()) {
    ssize_t count = ::write(descriptor, bytes.data() + written, bytes.size() - written);
    if (count < 0) {
      ::close(descriptor);
      error = "could not write " + temporary.string();
      return false;
    }
    written += static_cast<std::size_t>(count);
  }
  bool synced = ::fsync(descriptor) == 0;
  if (::close(descriptor) != 0 || !synced) {
    error = "could not flush " + temporary.string();
    return false;
  }
  if (::rename(temporary.c_str(), path.c_str()) != 0) {
    error = "could not replace " + path.string();
    return false;
  }
#endif
  return true;
}

std::optional<std::filesystem::path> executable_path() {
  std::error_code status;
#if defined(_WIN32)
  std::wstring path(MAX_PATH, L'\0');
  while (true) {
    DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0) {
      return std::nullopt;
    }
    if (length < path.size()) {
      path.resize(length);
      return std::filesystem::path(path);
    }
    path.resize(path.size() * 2);
  }
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) {
    return std::nullopt;
  }
  path.resize(std::char_traits<char>::length(path.c_str()));
  std::filesystem::path resolved = std::filesystem::canonical(path, status);
#elif defined(__linux__)
  std::filesystem::path resolved = std::filesystem::read_symlink("/proc/self/exe", status);
#else
  std::filesystem::path resolved;
  status = std::make_error_code(std::errc::function_not_supported);
#endif
#if !defined(_WIN32)
  if (status || resolved.empty()) {
    return std::nullopt;
  }
  return resolved;
#endif
}

} // namespace lucent::platform

namespace {
thread_local std::string c_api_result;
}

extern "C" const char *lucent_platform_user_data_directory(const char *application_name) {
  if (!application_name) {
    return nullptr;
  }
  auto directory = lucent::platform::user_data_directory(application_name);
  c_api_result = directory ? directory->string() : std::string{};
  return c_api_result.empty() ? nullptr : c_api_result.c_str();
}

extern "C" int lucent_platform_set_user_data_directory(const char *directory) {
  return lucent::platform::set_user_data_directory(directory ? directory : "") ? 1 : 0;
}

extern "C" int lucent_platform_ensure_user_data_directory(const char *application_name) {
  auto directory =
      application_name ? lucent::platform::user_data_directory(application_name) : std::nullopt;
  if (!directory) {
    return 0;
  }
  std::string error;
  return lucent::platform::ensure_user_data_directory(*directory, error) ? 1 : 0;
}
