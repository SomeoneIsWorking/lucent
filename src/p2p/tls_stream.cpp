#include "lucent/p2p/tls_stream.h"

#include "http_socket.h"
#include "tls_roots.h"

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <optional>
#include <span>
#include <utility>

namespace lucent::p2p {
namespace {

struct ContextFree {
  void operator()(SSL_CTX *context) const noexcept {
    SSL_CTX_free(context);
  }
};
struct SslFree {
  void operator()(SSL *ssl) const noexcept {
    SSL_free(ssl);
  }
};
struct BioFree {
  void operator()(BIO *bio) const noexcept {
    BIO_free(bio);
  }
};
struct X509Free {
  void operator()(X509 *certificate) const noexcept {
    X509_free(certificate);
  }
};

std::string openssl_error(std::string_view what) {
  std::array<char, 256> text{};
  const unsigned long code = ERR_get_error();
  ERR_clear_error();
  if (code == 0) {
    return std::string{what};
  }
  ERR_error_string_n(code, text.data(), text.size());
  return std::string{what} + ": " + text.data();
}

// The longest a handshake, a read or a write takes in all, however slowly the server feeds it.
constexpr std::chrono::milliseconds kOperationTime{5000};

// The server's certificate must name `host`, a name or an address.
bool expect_name(SSL *ssl, const std::string &host) {
  X509_VERIFY_PARAM *check = SSL_get0_param(ssl);
  return X509_VERIFY_PARAM_set1_ip_asc(check, host.c_str()) == 1 ||
         X509_VERIFY_PARAM_set1_host(check, host.c_str(), host.size()) == 1;
}

struct Outcome {
  int result = 0;
  // SSL_get_error's reason when `result` is not positive; WANT_READ or WANT_WRITE once time is up.
  int reason = SSL_ERROR_NONE;
};

// Runs `operation` on a socket that does not block until it is done, refused or out of time.
template <typename Operation>
Outcome drive(SSL *ssl, const net::TcpStream &tcp, Operation operation) {
  const auto until = std::chrono::steady_clock::now() + kOperationTime;
  for (;;) {
    ERR_clear_error();
    const int result = operation();
    if (result > 0) {
      return {.result = result, .reason = SSL_ERROR_NONE};
    }
    const int reason = SSL_get_error(ssl, result);
    if (reason != SSL_ERROR_WANT_READ && reason != SSL_ERROR_WANT_WRITE) {
      return {.result = result, .reason = reason};
    }
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
        until - std::chrono::steady_clock::now());
    if (!http::detail::wait_ready(tcp.native(),
                                  reason == SSL_ERROR_WANT_READ ? http::detail::Readiness::Read
                                                                : http::detail::Readiness::Write,
                                  left)) {
      return {.result = result, .reason = reason};
    }
  }
}

// Adds each certificate in `pem` to `store`; false if one does not read.
bool add_pem(X509_STORE *store, std::string_view pem) {
  const std::unique_ptr<BIO, BioFree> bio{
      BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()))};
  if (!bio) {
    return false;
  }
  bool any = false;
  while (true) {
    std::unique_ptr<X509, X509Free> certificate{
        PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr)};
    if (!certificate) {
      break;
    }
    // A duplicate of a root already there is not an error.
    X509_STORE_add_cert(store, certificate.get());
    any = true;
  }
  ERR_clear_error();
  return any;
}

std::unique_ptr<SSL_CTX, ContextFree> client_context(const TlsTrust &trust, std::string &error) {
  std::unique_ptr<SSL_CTX, ContextFree> context{SSL_CTX_new(TLS_client_method())};
  if (!context) {
    error = openssl_error("no TLS context");
    return nullptr;
  }
  SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION);
  SSL_CTX_set_verify(context.get(), SSL_VERIFY_PEER, nullptr);
  X509_STORE *store = SSL_CTX_get_cert_store(context.get());
  if (trust.system) {
    const std::string pem = system_roots_pem();
    if (pem.empty()) {
      SSL_CTX_set_default_verify_paths(context.get());
    } else {
      add_pem(store, pem);
    }
  }
  if (!trust.extra_pem.empty() && !add_pem(store, trust.extra_pem)) {
    error = "the extra roots hold no certificate";
    return nullptr;
  }
  return context;
}

} // namespace

namespace detail {

std::string pem_of_der(std::span<const std::uint8_t> der) {
  const unsigned char *bytes = der.data();
  const std::unique_ptr<X509, X509Free> certificate{
      d2i_X509(nullptr, &bytes, static_cast<long>(der.size()))};
  const std::unique_ptr<BIO, BioFree> bio{BIO_new(BIO_s_mem())};
  if (!certificate || !bio || PEM_write_bio_X509(bio.get(), certificate.get()) != 1) {
    ERR_clear_error();
    return {};
  }
  char *text = nullptr;
  const long length = BIO_get_mem_data(bio.get(), &text);
  return {text, static_cast<std::size_t>(length)};
}

} // namespace detail

struct TlsStream::Session {
  std::unique_ptr<net::TcpStream> tcp;
  std::unique_ptr<SSL_CTX, ContextFree> context;
  std::unique_ptr<SSL, SslFree> ssl;
};

TlsStream::TlsStream(std::unique_ptr<Session> session) noexcept : session_{std::move(session)} {
}

TlsStream::~TlsStream() {
  if (session_ && session_->ssl) {
    SSL_shutdown(session_->ssl.get());
  }
}

std::unique_ptr<TlsStream> TlsStream::connect(std::string_view name, std::uint16_t port,
                                              const TlsTrust &trust, std::string &error) {
  const std::optional<net::Endpoint> at =
      net::resolve_endpoint(std::string{name} + ":" + std::to_string(port));
  if (!at) {
    error = "cannot resolve " + std::string{name};
    return nullptr;
  }
  return connect(*at, name, trust, error);
}

std::unique_ptr<TlsStream> TlsStream::connect(const net::Endpoint &at, std::string_view name,
                                              const TlsTrust &trust, std::string &error) {
  auto session = std::make_unique<Session>();
  session->context = client_context(trust, error);
  if (!session->context) {
    return nullptr;
  }
  session->tcp = net::TcpStream::connect(at, error);
  if (!session->tcp) {
    return nullptr;
  }
  if (!http::detail::set_nonblocking(session->tcp->native())) {
    error = "the socket does not take a time limit";
    return nullptr;
  }
  session->ssl.reset(SSL_new(session->context.get()));
  const std::string host{name};
  if (!session->ssl ||
      SSL_set_fd(session->ssl.get(), static_cast<int>(session->tcp->native())) != 1 ||
      SSL_set_tlsext_host_name(session->ssl.get(), host.c_str()) != 1 ||
      !expect_name(session->ssl.get(), host)) {
    error = openssl_error("TLS setup failed");
    return nullptr;
  }
  SSL *ssl = session->ssl.get();
  const Outcome connected = drive(ssl, *session->tcp, [ssl] {
    return SSL_connect(ssl);
  });
  if (connected.result != 1) {
    const long verified = SSL_get_verify_result(session->ssl.get());
    error = verified != X509_V_OK ? std::string{"the certificate of "} + host +
                                        " is refused: " + X509_verify_cert_error_string(verified)
                                  : openssl_error("TLS handshake with " + host + " failed");
    return nullptr;
  }
  return std::unique_ptr<TlsStream>{new TlsStream{std::move(session)}};
}

bool TlsStream::send_all(std::string_view bytes, std::string &error) {
  SSL *ssl = session_->ssl.get();
  while (!bytes.empty()) {
    const int chunk = static_cast<int>(std::min<std::size_t>(bytes.size(), INT_MAX));
    const Outcome sent = drive(ssl, *session_->tcp, [ssl, bytes, chunk] {
      return SSL_write(ssl, bytes.data(), chunk);
    });
    if (sent.result <= 0) {
      error = openssl_error("TLS send failed");
      return false;
    }
    bytes.remove_prefix(static_cast<std::size_t>(sent.result));
  }
  return true;
}

net::ReadOutcome TlsStream::read_some(std::string &buffer) {
  std::array<char, 16384> chunk{};
  SSL *ssl = session_->ssl.get();
  const Outcome received = drive(ssl, *session_->tcp, [ssl, &chunk] {
    return SSL_read(ssl, chunk.data(), static_cast<int>(chunk.size()));
  });
  if (received.result > 0) {
    buffer.append(chunk.data(), static_cast<std::size_t>(received.result));
    return net::ReadOutcome::Data;
  }
  ERR_clear_error();
  switch (received.reason) {
  case SSL_ERROR_ZERO_RETURN:
    return net::ReadOutcome::Closed;
  case SSL_ERROR_WANT_READ:
  case SSL_ERROR_WANT_WRITE:
    return net::ReadOutcome::TimedOut;
  default:
    return net::ReadOutcome::Failed;
  }
}

std::unique_ptr<net::ByteStream> connect_stream(const net::Url &url, const TlsTrust &trust,
                                                std::string &error) {
  if (url.secure()) {
    return TlsStream::connect(url.host, url.port, trust, error);
  }
  const std::optional<net::Endpoint> at =
      net::resolve_endpoint(url.host + ":" + std::to_string(url.port));
  if (!at) {
    error = "cannot resolve " + url.host;
    return nullptr;
  }
  return net::TcpStream::connect(*at, error);
}

} // namespace lucent::p2p
