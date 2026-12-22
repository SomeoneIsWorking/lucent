#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace lucent::http::detail {

// SOCKET is pointer-width on Windows. Keeping it in an unsigned pointer-width
// value preserves its identity in the concurrent listener/client registries.
using Socket = std::uintptr_t;

#ifdef _WIN32
using NativeSocket = SOCKET;
using SocketLength = int;
constexpr Socket kInvalidSocket = static_cast<Socket>(INVALID_SOCKET);
#else
using NativeSocket = int;
using SocketLength = socklen_t;
constexpr Socket kInvalidSocket = static_cast<Socket>(-1);
#endif

inline NativeSocket native_socket(Socket socket) {
  return static_cast<NativeSocket>(socket);
}

inline Socket stored_socket(NativeSocket socket) {
  return static_cast<Socket>(socket);
}

inline bool is_invalid_socket(Socket socket) {
  return socket == kInvalidSocket;
}

#ifdef _WIN32
class SocketRuntime {
public:
  bool initialize() {
    std::call_once(once_, [this] {
      WSADATA data{};
      initialized_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    });
    return initialized_;
  }

private:
  std::once_flag once_;
  bool initialized_ = false;
};

// WSAStartup is process-scoped. Keep Winsock alive through static destruction
// so a late socket close never runs after WSACleanup.
inline constinit SocketRuntime socket_runtime;
#endif

inline bool initialize_socket_runtime() {
#ifdef _WIN32
  return socket_runtime.initialize();
#else
  return true;
#endif
}

inline int last_socket_error() {
#ifdef _WIN32
  return WSAGetLastError();
#else
  return errno;
#endif
}

inline bool socket_error_interrupted(int error) {
#ifdef _WIN32
  return error == WSAEINTR;
#else
  return error == EINTR;
#endif
}

inline bool socket_error_would_block(int error) {
#ifdef _WIN32
  return error == WSAEWOULDBLOCK || error == WSAETIMEDOUT;
#else
  return error == EAGAIN || error == EWOULDBLOCK;
#endif
}

inline Socket create_tcp_socket() {
  return stored_socket(::socket(AF_INET, SOCK_STREAM, 0));
}

inline Socket accept_socket(Socket listener) {
  return stored_socket(::accept(native_socket(listener), nullptr, nullptr));
}

inline void close_socket(Socket socket) {
  if (is_invalid_socket(socket)) {
    return;
  }
#ifdef _WIN32
  closesocket(native_socket(socket));
#else
  close(native_socket(socket));
#endif
}

inline void set_close_on_exec(Socket socket) {
#ifndef _WIN32
  int flags = fcntl(native_socket(socket), F_GETFD);
  if (flags >= 0) {
    unsigned int enabled_flags =
        static_cast<unsigned int>(flags) | static_cast<unsigned int>(FD_CLOEXEC);
    fcntl(native_socket(socket), F_SETFD, static_cast<int>(enabled_flags));
  }
#else
  (void)socket;
#endif
}

inline void set_socket_timeouts(Socket socket) {
#ifdef _WIN32
  DWORD timeout_ms = 5000;
  setsockopt(native_socket(socket), SOL_SOCKET, SO_RCVTIMEO,
             reinterpret_cast<const char *>(&timeout_ms), sizeof(timeout_ms));
  setsockopt(native_socket(socket), SOL_SOCKET, SO_SNDTIMEO,
             reinterpret_cast<const char *>(&timeout_ms), sizeof(timeout_ms));
#else
  timeval timeout{5, 0};
  setsockopt(native_socket(socket), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(native_socket(socket), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif
}

inline bool set_nonblocking(Socket socket) {
#ifdef _WIN32
  u_long on = 1;
  return ioctlsocket(native_socket(socket), FIONBIO, &on) == 0;
#else
  const int flags = fcntl(native_socket(socket), F_GETFL);
  if (flags < 0) {
    return false;
  }
  const unsigned int without_waiting =
      static_cast<unsigned int>(flags) | static_cast<unsigned int>(O_NONBLOCK);
  return fcntl(native_socket(socket), F_SETFL, static_cast<int>(without_waiting)) == 0;
#endif
}

enum class Readiness : std::uint8_t { Read, Write };

// Waits until `socket` is ready or broken; false once `wait` has passed.
inline bool wait_ready(Socket socket, Readiness readiness, std::chrono::milliseconds wait) {
  const auto until = std::chrono::steady_clock::now() + wait;
  for (;;) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
        until - std::chrono::steady_clock::now());
    if (left.count() <= 0) {
      return false;
    }
    pollfd entry{};
    entry.fd = native_socket(socket);
    entry.events = readiness == Readiness::Read ? POLLIN : POLLOUT;
#ifdef _WIN32
    const int ready = WSAPoll(&entry, 1, static_cast<int>(left.count()));
#else
    const int ready = poll(&entry, 1, static_cast<int>(left.count()));
#endif
    if (ready > 0) {
      return true;
    }
    if (ready < 0 && !socket_error_interrupted(last_socket_error())) {
      return true;
    }
  }
}

inline void set_reuse_address(Socket socket) {
  int reuse = 1;
#ifdef _WIN32
  setsockopt(native_socket(socket), SOL_SOCKET, SO_REUSEADDR,
             reinterpret_cast<const char *>(&reuse), sizeof(reuse));
#else
  setsockopt(native_socket(socket), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
}

inline std::ptrdiff_t send_bytes(Socket socket, const char *bytes, std::size_t size) {
#ifdef _WIN32
  auto bounded = static_cast<int>(
      (std::min)(size, static_cast<std::size_t>((std::numeric_limits<int>::max)())));
  int sent = ::send(native_socket(socket), bytes, bounded, 0);
  return sent == SOCKET_ERROR ? -1 : sent;
#else
  return ::send(native_socket(socket), bytes, size, MSG_NOSIGNAL);
#endif
}

inline std::ptrdiff_t receive_bytes(Socket socket, char *bytes, std::size_t size) {
#ifdef _WIN32
  auto bounded = static_cast<int>(
      (std::min)(size, static_cast<std::size_t>((std::numeric_limits<int>::max)())));
  int received = ::recv(native_socket(socket), bytes, bounded, 0);
  return received == SOCKET_ERROR ? -1 : received;
#else
  return ::recv(native_socket(socket), bytes, size, 0);
#endif
}

inline int shutdown_socket(Socket socket) {
#ifdef _WIN32
  return ::shutdown(native_socket(socket), SD_BOTH);
#else
  return ::shutdown(native_socket(socket), SHUT_RDWR);
#endif
}

} // namespace lucent::http::detail
