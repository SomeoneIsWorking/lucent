#include "lucent/p2p/rendezvous.h"

#include "lucent/byte_stream.h"
#include "lucent/log.h"
#include "lucent/p2p/crypto.h"
#include "lucent/p2p/directory.h"
#include "lucent/p2p/nostr.h"
#include "lucent/text.h"
#include "lucent/url.h"
#include "lucent/worker.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <set>
#include <stdexcept>
#include <utility>

namespace lucent::p2p {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// NIP-78 application data: addressable, so a friend's newer reply replaces the last.
constexpr int kReplyKind = 30078;
constexpr auto kAskEvery = 2s;
constexpr auto kFirstRetry = 2s;
constexpr auto kLastRetry = 30s;
// Distinct replies one host takes: a friend who tries again sends another.
constexpr std::size_t kMaxReplies = 8;
constexpr std::size_t kMaxContentBytes =
    2 * (crypto::kSealNonceBytes + kMaxReplyBytes + crypto::kSealTagBytes);

// What one relay may spend on one answer: its bytes, its time, and nothing once asked to stop.
struct Allowance {
  explicit Allowance(const StopToken &token) : stop{token} {
  }
  void renew() {
    bytes = kMaxRelayAnswerBytes;
    until = Clock::now() + kRelayAnswerTime;
  }
  bool spent() const {
    return bytes == 0 || Clock::now() >= until || stop.stop_requested();
  }

  StopToken stop;
  std::size_t bytes = 0;
  Clock::time_point until;
};

// A relay's stream under an allowance, which outlives it.
class AllowedStream final : public net::ByteStream {
public:
  AllowedStream(std::unique_ptr<net::ByteStream> stream, Allowance &allowance)
      : stream_{std::move(stream)}, allowance_{allowance} {
  }

  bool send_all(std::string_view bytes, std::string &error) override {
    if (allowance_.spent()) {
      error = "the relay used up its answer";
      return false;
    }
    return stream_->send_all(bytes, error);
  }
  net::ReadOutcome read_some(std::string &buffer) override {
    if (allowance_.spent()) {
      return net::ReadOutcome::Failed;
    }
    const std::size_t before = buffer.size();
    const net::ReadOutcome outcome = stream_->read_some(buffer);
    allowance_.bytes -= std::min(allowance_.bytes, buffer.size() - before);
    return outcome;
  }

private:
  std::unique_ptr<net::ByteStream> stream_;
  Allowance &allowance_;
};

std::unique_ptr<nostr::Relay> relay_at(const std::string &url, const TlsTrust &trust,
                                       Allowance &allowance, std::string &error) {
  const std::optional<net::Url> address = net::parse_url(url);
  if (!address || (address->scheme != "ws" && address->scheme != "wss")) {
    error = "not a ws:// or wss:// relay URL";
    return nullptr;
  }
  std::unique_ptr<net::ByteStream> stream = connect_stream(*address, trust, error);
  if (!stream) {
    return nullptr;
  }
  allowance.renew();
  return nostr::Relay::connect(std::make_unique<AllowedStream>(std::move(stream), allowance),
                               *address, error);
}

// A relay's own words may be in `error`: short and plain enough for a log.
std::string plain(std::string_view error) {
  std::string out{error.substr(0, 160)};
  std::replace_if(
      out.begin(), out.end(),
      [](char c) {
        return c < ' ' || c > '~';
      },
      '?');
  return out;
}

} // namespace

struct Rendezvous::Shared {
  Shared(const ReplyRelays &from, std::span<const std::uint8_t> secret, std::string_view label)
      : relays{from} {
    const auto derived = [&](std::string_view purpose, std::size_t length) {
      return crypto::hkdf_sha256(secret, crypto::bytes_of("lucent rendezvous v1"),
                                 std::string{label} + "\n" + std::string{purpose}, length);
    };
    sign_key = derived("sign", crypto::kKeyBytes);
    seal_key = derived("seal", crypto::kKeyBytes);
    slot = text::hex(derived("slot", 16));
    const std::optional<crypto::Bytes> public_key = crypto::schnorr_public_key(sign_key);
    if (!public_key) {
      throw std::runtime_error{"the invite's secret makes no signing key"};
    }
    signer = text::hex(*public_key);
  }
  ~Shared() {
    workers.clear();
    crypto::wipe(sign_key);
    crypto::wipe(seal_key);
  }
  Shared(const Shared &) = delete;
  Shared &operator=(const Shared &) = delete;
  Shared(Shared &&) = delete;
  Shared &operator=(Shared &&) = delete;

  // Runs `visit` against each relay on a thread of its own, so one that stalls holds up no other:
  // again on the same connection until it says it is done, reconnecting ever slower when it fails.
  template <typename Visit> void each_relay(const Visit &visit) {
    workers.reserve(relays.urls.size());
    for (const std::string &url : relays.urls) {
      workers.emplace_back([this, url, visit](const StopToken &stop) {
        Allowance allowance{stop};
        std::chrono::seconds retry = kFirstRetry;
        do {
          std::string error;
          const std::unique_ptr<nostr::Relay> relay = relay_at(url, relays.trust, allowance, error);
          while (relay && visit(*relay, error)) {
            retry = kFirstRetry;
            if (stop.sleep_for(kAskEvery)) {
              return;
            }
            allowance.renew();
          }
          if (error.empty() || stop.stop_requested()) {
            return;
          }
          lucent::log(Level::Info, "p2p", url + " carries no reply: " + plain(error));
          retry = std::min<std::chrono::seconds>(retry * 2, kLastRetry);
        } while (!stop.sleep_for(retry));
      });
    }
  }

  // One look at `relay` for the reply; false, with `error`, when it did not answer.
  bool look(nostr::Relay &relay, std::string &error) {
    const std::string filter = "{\"kinds\":[" + std::to_string(kReplyKind) + "],\"authors\":[\"" +
                               signer + "\"],\"#d\":[\"" + slot + "\"],\"limit\":1}";
    const std::optional<std::vector<nostr::Event>> events =
        relay.query(filter, kMaxContentBytes, error);
    if (!events) {
      return false;
    }
    for (const nostr::Event &event : *events) {
      if (std::optional<std::string> reply = opened(event)) {
        const std::lock_guard lock{mutex};
        if (seen.size() < kMaxReplies && seen.insert(*reply).second) {
          arrived.push_back(std::move(*reply));
        }
      }
    }
    return true;
  }

  // Leaves `event` with `relay`; false, with no `error`, once it took it.
  bool leave(nostr::Relay &relay, const nostr::Event &event, std::string &error) {
    if (relay.publish(event, error)) {
      error.clear();
      left = true;
    }
    return false;
  }

  nostr::Event event_of(std::string_view reply) const {
    const crypto::Bytes nonce = crypto::random_bytes(crypto::kSealNonceBytes);
    nostr::Event event;
    event.created_at = unix_seconds();
    event.kind = kReplyKind;
    event.tags = {{"d", slot},
                  {"expiration", std::to_string(event.created_at + kReplyKept.count())}};
    event.content = text::hex(crypto::bytes_of(std::string{crypto::text_of(nonce)} +
                                               crypto::seal(seal_key, nonce, slot, reply)));
    if (!nostr::sign(event, sign_key)) {
      throw std::runtime_error{"the reply does not sign"};
    }
    return event;
  }

  // The reply `event` carries, whose id and signature checked out; nothing for another signer or
  // name, a stale one, or one this invite did not seal.
  std::optional<std::string> opened(const nostr::Event &event) const {
    const std::int64_t now = unix_seconds();
    if (event.pubkey != signer || event.kind != kReplyKind || event.tag("d") != slot ||
        event.created_at < now - kReplyClockSkew.count() ||
        event.created_at > now + kReplyClockSkew.count()) {
      return std::nullopt;
    }
    const std::optional<std::vector<std::uint8_t>> bytes = text::from_hex(event.content);
    if (!bytes || bytes->size() <= crypto::kSealNonceBytes + crypto::kSealTagBytes) {
      return std::nullopt;
    }
    const std::span<const std::uint8_t> all{*bytes};
    return crypto::open(seal_key, all.first(crypto::kSealNonceBytes), slot,
                        crypto::text_of(all.subspan(crypto::kSealNonceBytes)));
  }

  ReplyRelays relays;
  crypto::Bytes sign_key;
  crypto::Bytes seal_key;
  std::string signer;
  std::string slot;
  std::atomic<bool> left{false};
  std::mutex mutex;
  std::deque<std::string> arrived;
  std::set<std::string> seen;
  std::vector<Worker> workers;
};

Rendezvous::Rendezvous(const ReplyRelays &relays, std::span<const std::uint8_t> secret,
                       std::string_view label)
    : shared_{std::make_unique<Shared>(relays, secret, label)} {
  shared_->each_relay([shared = shared_.get()](nostr::Relay &relay, std::string &error) {
    return shared->look(relay, error);
  });
}

Rendezvous::Rendezvous(const ReplyRelays &relays, std::string_view reply,
                       std::span<const std::uint8_t> secret, std::string_view label)
    : shared_{std::make_unique<Shared>(relays, secret, label)} {
  if (reply.empty() || reply.size() > kMaxReplyBytes) {
    throw std::invalid_argument{"a relay carries a reply of 1 to 512 bytes"};
  }
  shared_->each_relay([shared = shared_.get(),
                       event = shared_->event_of(reply)](nostr::Relay &relay, std::string &error) {
    return shared->leave(relay, event, error);
  });
}

Rendezvous::~Rendezvous() {
  for (Worker &worker : shared_->workers) {
    worker.request_stop();
  }
}

std::optional<std::string> Rendezvous::take() {
  const std::lock_guard lock{shared_->mutex};
  if (shared_->arrived.empty()) {
    return std::nullopt;
  }
  std::string reply = std::move(shared_->arrived.front());
  shared_->arrived.pop_front();
  return reply;
}

bool Rendezvous::left() const {
  return shared_->left;
}

} // namespace lucent::p2p
