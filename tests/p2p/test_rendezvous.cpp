// A friend's reply through relays on loopback: it reaches the host once and names nothing a relay
// can read; a stranger who sees the relay's traffic can neither replace nor flood it; a stale, a
// future, a re-signed and another invite's reply are refused; relays that stall, flood or are not
// there hold nothing up; and two connectors whose direct try fails meet by it alone, on an invite
// that then works for nobody else; two whose NATs both vary are both told in seconds. `--live`
// carries random bytes through each default public relay instead and says which held them.
#include "lucent/p2p/rendezvous.h"

#include "lucent/http.h"
#include "lucent/p2p/connector.h"
#include "lucent/p2p/crypto.h"
#include "lucent/p2p/directory.h"
#include "lucent/p2p/nostr_directory.h"
#include "lucent/p2p/nostr_relay.h"
#include "lucent/p2p/reliable_link.h"
#include "lucent/text.h"
#include "p2p/stun_responder.h"
#include "lucent/websocket.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>

namespace {

using namespace lucent::p2p;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kLabel = "lucent-test";
constexpr std::string_view kReply = "TSR-A-REPLY-WITH-AN-ADDRESS";

template <class Done> bool wait_until(Done done, std::chrono::milliseconds limit = 6s) {
  for (const auto until = Clock::now() + limit; Clock::now() < until;) {
    if (done()) {
      return true;
    }
    std::this_thread::sleep_for(10ms);
  }
  return false;
}

// A relay whose every client `serve` answers.
class RelayServer {
public:
  explicit RelayServer(std::function<void(lucent::http::WebSocket &)> serve)
      : server_{lucent::http::ServerOptions{.max_connections = 32},
                [serve = std::move(serve)](const lucent::http::Request &request) {
                  return lucent::http::websocket_upgrade(request, serve);
                }} {
    const bool started = server_.start();
    assert(started);
  }
  std::string url() const {
    return "ws://127.0.0.1:" + std::to_string(server_.port());
  }

private:
  lucent::http::Server server_;
};

std::optional<std::string> arrival(Rendezvous &host) {
  std::optional<std::string> reply;
  wait_until([&] {
    reply = host.take();
    return reply.has_value();
  });
  return reply;
}

bool taken(Rendezvous &host) {
  return host.take().has_value();
}

std::vector<nostr::Event> held(nostr::RelayStore &store) {
  std::string error;
  const std::optional<lucent::json::Value> all = lucent::json::parse("[{}]", error);
  assert(all && all->array());
  return store.query(*all->array());
}

// The keys an invite's secret gives, as rendezvous.cpp derives them.
crypto::Bytes derived(const crypto::Bytes &secret, std::string_view purpose, std::size_t length) {
  return crypto::hkdf_sha256(secret, crypto::bytes_of("lucent rendezvous v1"),
                             std::string{kLabel} + "\n" + std::string{purpose}, length);
}

nostr::Event reply_event(const crypto::Bytes &sealed_by, const crypto::Bytes &signed_by,
                         const crypto::Bytes &filed_by, std::int64_t created_at) {
  const std::string slot = lucent::text::hex(derived(filed_by, "slot", 16));
  const crypto::Bytes nonce = crypto::random_bytes(crypto::kSealNonceBytes);
  nostr::Event event;
  event.created_at = created_at;
  event.kind = 30078;
  event.tags = {{"d", slot}};
  event.content = lucent::text::hex(crypto::bytes_of(
      std::string{crypto::text_of(nonce)} +
      crypto::seal(derived(sealed_by, "seal", crypto::kKeyBytes), nonce, slot, kReply)));
  const bool signs = nostr::sign(event, derived(signed_by, "sign", crypto::kKeyBytes));
  assert(signs);
  return event;
}

void a_reply_reaches_the_host_once() {
  nostr::RelayStore store;
  RelayServer server{[&store](lucent::http::WebSocket &socket) {
    store.serve(socket);
  }};
  // One relay that is not there and one that is.
  const ReplyRelays relays{{"ws://127.0.0.1:9", server.url()}, {}};
  const crypto::Bytes secret = crypto::random_bytes(16);
  Rendezvous host{relays, secret, kLabel};
  Rendezvous guest{relays, kReply, secret, kLabel};
  assert(wait_until([&] {
    return guest.left();
  }));
  const std::optional<std::string> reply = arrival(host);
  assert(reply == kReply);
  std::this_thread::sleep_for(2500ms);
  const bool again = taken(host);
  assert(!again);

  // What the relay holds names neither the reply, the application nor the secret.
  const std::vector<nostr::Event> events = held(store);
  assert(events.size() == 1);
  const std::string seen = nostr::to_json(events.front());
  assert(seen.find("TSR") == std::string::npos && seen.find(kLabel) == std::string::npos);
  assert(seen.find(lucent::text::hex(crypto::bytes_of(kReply))) == std::string::npos);
  assert(seen.find(lucent::text::hex(secret)) == std::string::npos);
}

void a_stranger_cannot_file_or_flood() {
  nostr::RelayStore store;
  RelayServer server{[&store](lucent::http::WebSocket &socket) {
    store.serve(socket);
  }};
  const crypto::Bytes secret = crypto::random_bytes(16);
  const std::int64_t now = unix_seconds();
  // The stranger read the name off the relay and files under it, newer than the friend.
  std::string reason;
  for (int count = 0; count < 300; ++count) {
    const crypto::Bytes stranger = crypto::random_bytes(16);
    const bool filed = store.accept(reply_event(stranger, stranger, secret, now + 60), reason);
    assert(filed);
  }
  const bool filed = store.accept(reply_event(secret, secret, secret, now), reason);
  assert(filed);
  Rendezvous host{ReplyRelays{{server.url()}, {}}, secret, kLabel};
  const std::optional<std::string> reply = arrival(host);
  const bool again = taken(host);
  assert(reply == kReply && !again);
}

// A relay that answers every query with `events`, whatever was asked.
std::function<void(lucent::http::WebSocket &)> lying(std::vector<nostr::Event> events,
                                                     std::atomic<int> &asked) {
  return [events = std::move(events), &asked](lucent::http::WebSocket &socket) {
    std::string error;
    while (const std::optional<std::string> text = socket.receive_text(error)) {
      const std::optional<lucent::json::Value> message = lucent::json::parse(*text, error);
      if (!message || !message->array() || *(*message->array())[0].string() != "REQ") {
        continue;
      }
      const std::string id = lucent::text::json_quote(*(*message->array())[1].string());
      for (const nostr::Event &event : events) {
        socket.send_text("[\"EVENT\"," + id + "," + nostr::to_json(event) + "]", error);
      }
      socket.send_text("[\"EOSE\"," + id + "]", error);
      ++asked;
    }
  };
}

void a_lying_relay_gives_nothing() {
  const crypto::Bytes secret = crypto::random_bytes(16);
  const crypto::Bytes other = crypto::random_bytes(16);
  const std::int64_t now = unix_seconds();
  nostr::Event changed = reply_event(secret, secret, secret, now);
  changed.content[0] = changed.content[0] == '0' ? '1' : '0';
  nostr::Event short_one = reply_event(secret, secret, secret, now);
  short_one.content = "00";
  nostr::sign(short_one, derived(secret, "sign", crypto::kKeyBytes));
  nostr::Event long_one = short_one;
  long_one.content = std::string(20000, 'a');
  nostr::sign(long_one, derived(secret, "sign", crypto::kKeyBytes));
  std::atomic<int> asked{0};
  RelayServer server{
      lying({reply_event(secret, secret, secret, now - 3600),
             reply_event(secret, secret, secret, now + 3600),
             reply_event(secret, other, secret, now), reply_event(other, secret, secret, now),
             reply_event(secret, secret, other, now), changed, short_one, long_one},
            asked)};
  Rendezvous host{ReplyRelays{{server.url()}, {}}, secret, kLabel};
  assert(wait_until([&] {
    return asked >= 2;
  }));
  const bool again = taken(host);
  assert(!again);
}

void hostile_relays_hold_nothing_up() {
  nostr::RelayStore store;
  RelayServer honest{[&store](lucent::http::WebSocket &socket) {
    store.serve(socket);
  }};
  std::atomic<std::size_t> flooded{0};
  RelayServer flooding{[&flooded](lucent::http::WebSocket &socket) {
    std::string error;
    const std::string junk = "[\"NOTICE\",\"" + std::string(8000, 'x') + "\"]";
    while (socket.send_text(junk, error)) {
      flooded += junk.size();
    }
  }};
  RelayServer silent{[](lucent::http::WebSocket &socket) {
    std::string error;
    while (socket.receive_text(error)) {
    }
  }};
  const ReplyRelays relays{{flooding.url(), silent.url(), honest.url()}, {}};
  const crypto::Bytes secret = crypto::random_bytes(16);
  const auto started = Clock::now();
  {
    Rendezvous host{relays, secret, kLabel};
    Rendezvous guest{ReplyRelays{{honest.url()}, {}}, kReply, secret, kLabel};
    const std::optional<std::string> reply = arrival(host);
    assert(reply == kReply);
  }
  assert(Clock::now() - started < 14s);
  // One connection's allowance and what the sockets buffer, not a stream without end.
  assert(flooded < std::size_t{32} * 1024 * 1024);
}

ConnectorConfig loopback_config(const std::string &relay) {
  ConnectorConfig config;
  config.direct.stun_servers = "";
  config.direct.router = false;
  lucent::net::Ipv4Interface lab;
  lab.name = "lab0";
  lab.address = 0x7F000001u;
  lab.netmask = 0xFF000000u;
  lab.up = true;
  lab.running = true;
  config.direct.interfaces = std::vector<lucent::net::Ipv4Interface>{lab};
  config.prefixes = {"TST", "TSR"};
  config.label = std::string{kLabel};
  config.relays.urls = {relay};
  config.patience.direct = 300ms;
  return config;
}

void connectors_meet_by_a_carried_reply_and_the_invite_is_spent() {
  nostr::RelayStore store;
  RelayServer server{[&store](lucent::http::WebSocket &socket) {
    store.serve(socket);
  }};
  Connector host{loopback_config(server.url())};
  assert(wait_until([&] {
    return host.view().step == Connector::Step::Inviting;
  }));
  CodeProblem problem{};
  const std::optional<Invite> invite = read_invite(host.view().code, {"TST", "TSR"}, problem);
  assert(invite && invite->descriptor.direct);
  // The host's address as a NAT that lets nobody in shows it: only the reply finds the way.
  Invite walled = *invite;
  walled.descriptor.direct->port = 9;
  Connector guest{loopback_config(server.url()), walled};
  assert(wait_until([&] {
    return guest.view().step == Connector::Step::Connected;
  }));
  const std::unique_ptr<Connection> friend_side = guest.take();
  assert(friend_side && friend_side->role == Role::Friend);

  // The same invite again, while the host goes on: the code was good for one friend.
  ReliableLink link{*friend_side->path,
                    friend_side->peer,
                    {friend_side->keys.key(kLinkPurpose, Role::Friend),
                     friend_side->keys.key(kLinkPurpose, Role::Host)},
                    LinkCaps{0, 16}};
  link.send(1, "hi");
  assert(wait_until([&] {
    link.pump(1ms);
    return host.view().step == Connector::Step::Connected;
  }));
  const std::unique_ptr<Connection> host_side = host.take();
  assert(host_side && host_side->keys == friend_side->keys);
  ConnectorConfig late = loopback_config(server.url());
  late.patience.friend_tries = 2s;
  Connector second{late, *invite};
  assert(wait_until([&] {
    return second.view().step == Connector::Step::Failed;
  }));
}

int live() {
  int carried = 0;
  for (const std::string_view url : kDefaultNostrRelays) {
    const ReplyRelays relay{{std::string{url}}, {}};
    const crypto::Bytes secret = crypto::random_bytes(16);
    const std::string reply = lucent::text::hex(crypto::random_bytes(40));
    const auto started = Clock::now();
    Rendezvous host{relay, secret, kLabel};
    Rendezvous guest{relay, reply, secret, kLabel};
    std::optional<std::string> arrived;
    const bool came = wait_until(
        [&] {
          arrived = host.take();
          return arrived.has_value();
        },
        10s);
    const auto took =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count();
    std::printf("%s: %s after %lld ms\n", std::string{url}.c_str(),
                came && arrived == reply ? "carried it" : "did not", static_cast<long long>(took));
    carried += came ? 1 : 0;
  }
  return carried > 0 ? 0 : 1;
}

// Two STUN servers that each see another port, as a NAT that varies its mapping shows.
void two_strict_networks_both_hear_it_at_once() {
  nostr::RelayStore store;
  RelayServer server{[&store](lucent::http::WebSocket &socket) {
    store.serve(socket);
  }};
  const test::StunResponder first;
  const test::StunResponder second{1};
  ConnectorConfig config = loopback_config(server.url());
  config.direct.stun_servers = first.address() + "," + second.address();
  const auto started = Clock::now();
  Connector host{config};
  assert(wait_until([&] {
    return host.view().step == Connector::Step::Inviting;
  }));
  CodeProblem problem{};
  std::optional<Invite> invite = read_invite(host.view().code, {"TST", "TSR"}, problem);
  assert(invite && invite->descriptor.direct && invite->descriptor.direct->varying);
  invite->descriptor.direct->port = 9;
  invite->descriptor.direct->publics.clear();
  Connector guest{config, *invite};
  assert(wait_until([&] {
    return host.view().step == Connector::Step::Failed;
  }));
  assert(guest.view().step == Connector::Step::Failed);
  assert(host.view().failure == Connector::Failure::Unreachable &&
         guest.view().failure == Connector::Failure::Unreachable);
  assert(Clock::now() - started < 12s);
}

} // namespace

int main(int argc, char **argv) {
  if (argc == 2 && std::string_view{argv[1]} == "--live") {
    return live();
  }
  a_reply_reaches_the_host_once();
  a_stranger_cannot_file_or_flood();
  a_lying_relay_gives_nothing();
  hostile_relays_hold_nothing_up();
  connectors_meet_by_a_carried_reply_and_the_invite_is_spent();
  two_strict_networks_both_hear_it_at_once();
  std::puts("lucent p2p rendezvous tests passed");
  return 0;
}
