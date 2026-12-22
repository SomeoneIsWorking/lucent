#include "lucent/p2p/tls_stream.h"

#include <openssl/x509.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace lucent::p2p {
namespace {

// Where the distributions keep every root in one file: Debian, Ubuntu, Arch and Gentoo; Fedora
// and its kin; openSUSE; Alpine and the BSDs.
constexpr std::array kBundles{
    "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
    "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"};

bool openssl_finds_roots() {
  std::error_code error;
  return std::getenv(X509_get_default_cert_file_env()) != nullptr ||
         std::getenv(X509_get_default_cert_dir_env()) != nullptr ||
         std::filesystem::exists(X509_get_default_cert_file(), error) ||
         std::filesystem::exists(X509_get_default_cert_dir(), error);
}

} // namespace

std::string system_roots_pem() {
  if (openssl_finds_roots()) {
    return {};
  }
  // An OpenSSL a package carries from another distribution looks where that one keeps its roots.
  for (const char *path : kBundles) {
    std::ifstream file(path, std::ios::binary);
    std::string pem((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (!pem.empty()) {
      return pem;
    }
  }
  return {};
}

} // namespace lucent::p2p
