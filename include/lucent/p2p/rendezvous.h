#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lucent/p2p/tls_stream.h"

// A friend's reply code carried to the host by public Nostr relays, so nobody passes a second code
// by hand. Both sides derive everything from the invite's secret: the key that signs the reply, the
// key that seals it and the name it is filed under. So a relay learns neither what it carries nor
// for which game, refuses to file anyone else's reply there, and the host asks for that one signer
// alone. What comes back is still hostile until it is signed by that key, opens under the other and
// is fresh. `docs/p2p.md` ("Rendezvous") says what a relay still sees.
namespace lucent::p2p {

struct ReplyRelays {
  // ws:// or wss://; none leaves the reply to the players.
  std::vector<std::string> urls;
  TlsTrust trust;
};

// The longest reply a relay carries.
inline constexpr std::size_t kMaxReplyBytes = 512;
// A reply signed further than this from this machine's clock, either way, is refused.
inline constexpr std::chrono::seconds kReplyClockSkew{std::chrono::minutes{15}};
// The relays are asked to drop a reply after this.
inline constexpr std::chrono::seconds kReplyKept{std::chrono::minutes{10}};
// What one relay may send, and take, for one answer.
inline constexpr std::size_t kMaxRelayAnswerBytes = std::size_t{64} * 1024;
inline constexpr std::chrono::seconds kRelayAnswerTime{8};

class Rendezvous {
public:
  // The host: asks every relay for the reply until destroyed.
  Rendezvous(const ReplyRelays &relays, std::span<const std::uint8_t> secret,
             std::string_view label);
  // The friend: leaves `reply` with every relay, trying again until one takes it or destroyed.
  // Throws std::invalid_argument for a reply past kMaxReplyBytes.
  Rendezvous(const ReplyRelays &relays, std::span<const std::uint8_t> secret,
             std::string_view label, std::string_view reply);
  // Stops within the wait a relay is in, a few seconds at most.
  ~Rendezvous();
  Rendezvous(const Rendezvous &) = delete;
  Rendezvous &operator=(const Rendezvous &) = delete;
  Rendezvous(Rendezvous &&) = delete;
  Rendezvous &operator=(Rendezvous &&) = delete;

  // The host: a reply that arrived, each once.
  std::optional<std::string> take();
  // The friend: whether a relay holds the reply.
  bool left() const;

private:
  struct Shared;
  std::unique_ptr<Shared> shared_;
};

} // namespace lucent::p2p
