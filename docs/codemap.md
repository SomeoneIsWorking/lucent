# Codemap

Lucent is a dependency-free C++20 infrastructure library. Each public header has one cohesive
implementation owner; consumers compose the pieces and retain all application-specific policy.
Clang is the verification toolchain; compatible GCC and AppleClang consumers are accepted.

| Subsystem | Status | Where | Gap/next |
|---|---|---|---|
| Configuration (environment) | real, tested | `include/lucent/config.h`, `src/config.cpp` | Cached environment configuration only; the primitive `cvar` reads its environment layer from |
| Layered CVars | real; base layering tested, new parts untested | `include/lucent/cvar.hpp`, `include/lucent/cvar_c.h`, `src/cvar.cpp`, `tests/test_cvar.cpp` | `Var<T>` (bool/long/double/string) with layers default < file (`name = value`) < environment or `--set` < runtime, each layer queryable (`has`, `at`, `layer_string`, `clear`); `Persistence::RunOnly` vars never touch the file; `Options::env_name` binds an exact environment name instead of the prefixed one; a value that does not parse is logged and ignored. C ABI for C consumers; unknown file keys preserved on rewrite. The runtime layer, per-layer queries, `RunOnly`, `env_name` and the parse warning have no test. Change subscriptions not ported |
| Bug report | real, tested | `include/lucent/bug_report.h`, `src/bug_report.cpp`, `tests/test_bug_report.cpp` | `lucent::bug_report`: a report's content, its two renderings (`report.json` in format `bug-report/1`, `README.md`) and its folder's lifecycle (`Draft`: open, attach, commit and rename, discard, prune abandoned drafts). Consumers own the hotkey, freezing, captures, the form and the reports' root; `SomeoneIsWorking/bug-report` is the RmlUi form on top. |
| Names out of a text | real, tested on Linux and under Wine; macOS and Android unrun | `include/lucent/privacy.h`, `src/privacy.cpp`, `tests/test_privacy.cpp` | `lucent::privacy::anonymise`: `~` for the home folder in every spelling, `<user>`, `<computer>`. `bug_report::Draft` puts facts, labels, reproduction and `attach_text` files through it. |
| Content identity | real, tested | `include/lucent/content.h`, `src/content.cpp`, `tests/test_content.cpp` | Dependency-free SHA-256 for memory and streaming files; consumers own expected digests and title policy |
| Linux native file selection | Optional GTK3 owner | `include/lucent/file_dialog.h`, `src/file_dialog.cpp`, `tests/test_file_dialog.cpp` | `lucent::file_dialog::FileDialog` owns one main-thread native chooser, nonblocking polling, and cancellation/teardown. Consumers own selection wording and file interpretation. |
| Linux asynchronous file reading | Optional GIO owner | `include/lucent/file_read.h`, `src/file_read.cpp`, `src/file_read_open.h`, `src/file_read_open.cpp`, `tests/test_file_read.cpp` | `lucent::file_read::FileRead` owns bounded asynchronous reads and cancellation lifetime; the private open seam owns nonblocking descriptor acquisition and regular-file validation. Consumers choose the byte budget and parse content. Both Linux file owners link through optional `lucent::file_dialog`. |
| Immutable native backing files | Optional GIO worker owner | `include/lucent/file_store.h`, `src/file_store.cpp`, `src/file_store_directory.h`, `src/file_store_directory.cpp`, `tests/test_file_store.cpp` | `lucent::file_store::FileStore` owns asynchronous byte staging, aggregate reservations, and result lifetime. Its private directory peer owns cryptographic names, exclusive creation, permissions, writes, and exact-file cleanup. Consumers choose bytes/suffix/budgets and release native readers before terminal store teardown. |
| Logging | real, tested | `include/lucent/log.h`, `src/log.cpp`, `tests/test_core_portability.cpp` | Thread-safe text sinks; every stderr, file, and installed-sink record carries a millisecond UTC ISO 8601 timestamp. Raw logging, sinks, channels, and line lifecycle compile without `<format>`; formatted convenience templates are feature-detected, and a formatter that throws is reported in the logged line instead of escaping the level helper (`tests/test_lucent.cpp`). |
| Bounded HTTP | real, tested | `include/lucent/http.h`, `src/http.cpp` | Loopback is the default. An explicit local-network scope binds all IPv4 interfaces for authenticated, opt-in sharing routes; Lucent supplies no authentication or TLS. Handlers see the request headers (`Request::header`, case-insensitive) and may add response headers, refused with a 500 if they hold a line break. Responses can stream a consumer-authorised regular file in bounded blocks; Lucent does not choose files or authorize paths. One request per connection; no keep-alive or chunked transfer. Request framing and diagnostics use the raw logging boundary and do not impose the optional formatting API on consumers. |
| HTTP client | real, tested | `include/lucent/http_client.h`, `src/http_client.cpp`, `include/lucent/websocket.h`, `src/websocket.cpp`, `include/lucent/byte_stream.h`, `src/byte_stream.cpp` | `fetch` sends one HTTP request with a body cap, to a loopback or LAN IPv4 host (UPnP routers) or over any `net::ByteStream` (TLS for the lobby board); `get_loopback`/`post_loopback` are its 127.0.0.1 shorthand (Content-Length, close or chunked framing; redirects returned, not followed). `WebSocket` (`websocket.h`) is RFC 6455 text framing for either end (a client masks, a server requires masks), with ping replies, fragment reassembly and a 16 MiB message bound; `websocket_upgrade` answers a `Server` request with 101 and takes the connection over (`Response::takeover`). `WebSocketClient` is its client handshake, over any `net::ByteStream`: `TcpStream` (5 s waits) for loopback debugging protocols such as Chrome DevTools, TLS from `lucent::online`. |
| Network interfaces | real, tested | `include/lucent/network_interfaces.h`, `src/network_interfaces.cpp`, `tests/test_network_interfaces.cpp` | `lucent::net::ipv4_interfaces` lists every IPv4 interface, virtual networks included, with netmask, directed broadcast (only when the interface can broadcast), the Windows adapter description, and up, running (carrier), loopback, multicast and point-to-point flags: `getifaddrs`, `SIOCGIFCONF` below Android API 24, `GetAdaptersAddresses` on Windows (none on PPP or tunnels). The broadcast is always derived from address and netmask: an address added without `brd` makes getifaddrs report the interface's own address as its broadcast. `lan_broadcasts` is the one rule for which addresses reach every LAN: running, non-loopback, broadcast-capable. `default_gateway` reads the IPv4 default route (`/proc/net/route`, the BSD routing sysctl, `GetAdaptersAddresses`). Consumers own sockets and send policy |
| Stoppable worker thread | real, tested | `include/lucent/worker.h`, `tests/test_worker.cpp` | `lucent::Worker` runs a body with a `StopToken` (`stop_requested`, `sleep_for` that wakes on stop) and asks it to stop and joins it when destroyed or replaced; Lucent's stand-in for `std::jthread`, which Android NDK 28's libc++ keeps experimental. |
| Stop requests | real, tested | `include/lucent/stop_signals.h`, `src/stop_signals.cpp`, `tests/test_stop_signals.cpp` | `lucent::StopSignals` is what a server executable waits on before it shuts down: SIGINT and SIGTERM taken by `sigwait` on POSIX (blocked before any thread starts), console control events on Windows. |
| IPv4 UDP socket | real, tested through p2p | `include/lucent/ipv4.h`, `include/lucent/udp_socket.h`, `src/ipv4.cpp`, `src/udp_socket.cpp` | `lucent::net::Endpoint` (host byte order), dotted parsing, name resolution and the private-range rule; `UdpSocket` binds every interface, sends (also hop-limited, to open only the near NAT) and receives with a bounded wait. Shares `src/http_socket.h`'s Winsock runtime. |
| Peer-to-peer transport | real, proved by openSU's NAT lab | `include/lucent/p2p/`, `src/p2p/`, `tests/p2p/`, `docs/p2p.md` | Optional `lucent::online` (OpenSSL libcrypto and libssl) and `lucent::zerotier` (libzt). `crypto` (with BIP-340 Schnorr on secp256k1 in `schnorr.cpp`), `packet_seal`, `path` (backend datagram socket), `descriptor` (per-backend reach and invite/reply codes), `stun`, `nat_pmp`, `upnp_igd`, `port_lease`, `direct` (gathering, `reachable_locals`), `handshake` (sealed Hello/Welcome/Knock, X25519, `SessionKeys`), `reliable_link` (capped ordered messages), `path_bridge` (a runner's datagrams over this process's path), `virtual_lan` (a LAN game's many friends at 10.254.0.x), `tls_stream` (TLS over TCP, libssl; `tls_roots_*` per OS), `nostr` (NIP-01 events and one relay), `directory` (the lobby list and mailbox interface), `letter` (sealed letters between two keys), `lobby_seats` (`LobbyHost`/`LobbyGuest`: a seat asked for and given by letter), `nostr_directory` (lobbies on Nostr relays), `firebase_directory` (lobbies in a Firebase Realtime Database), `lobby_board`, `http_directory` and `lobby_server_main.cpp` (`lucent_lobby_server`: the self-hosted lobby list), `zerotier_paths` (the connector's ZeroTier seam), `zerotier` (`lucent::zerotier`: the embedded libzt node on the application's ad-hoc network), `zerotier_root_main.cpp` (`lucent_zerotier_root`: a lab's own root), `nostr_relay` and `nostr_relay_main.cpp` (`lucent_nostr_relay`: a lab's own relay, checking every event as public relays do), `rendezvous` (the friend's reply carried to the host by Nostr relays), `connector` (invite → reply → found, every backend at once). |
| Rollback netplay | real, tested | `include/lucent/rollback/session.h`, `src/rollback/session.cpp`, `tests/test_rollback.cpp`, `docs/rollback.md` | `lucent::rollback::Session`: input exchange for up to 8 slots, prediction, rewind and resimulate through the game's `Runtime` (save, load, setInputs, advance(resimulating), hash), input delay, a stall instead of outrunning the ring, final-hash desync detection; no transport, the application carries its messages. |
| Touch routing | real, tested | `include/lucent/touch.h`, `src/touch.cpp` | Stable zone events retain both capture origin and current position for relative gestures. The C++ router owns stable capture semantics; Android lifecycle and contact acquisition belong to the separate shared android-port framework; titles own safe-area layout and game-action mapping. |
| Devices of players | real, tested | `include/lucent/player_devices.h`, `src/player_devices.cpp`, `tests/test_player_devices.cpp` | `lucent::player_devices::Seats`: the first player holds a keyboard and a gamepad, the others one device; a moved device trades places, an unplugged one keeps its own; `start` says whether Start is the game's, joins, or has to ask; `places`/`restore` for settings. No SDL types, no drawing. |
| Load-independent cost | real, tested | `include/lucent/thread_work_counter.h`, `include/lucent/work_clock.h`, `include/lucent/count_histogram.h`, `include/lucent/operation_meter.h`, `src/thread_work_counter.cpp`, `src/work_clock.cpp`, `src/count_histogram.cpp`, `src/operation_meter.cpp`, `tests/test_perf.cpp` | `lucent::perf::ThreadWorkCounter` reads the calling thread's user-space instructions retired (`perf_event_open`, one event per PMU on a hybrid CPU), else its CPU time (Linux without a PMU, macOS, Windows), and says which. `WorkClock` sums the threads that hand control to each other (a thread and the fibers-on-threads it resumes) by banking at each `leave`/`enter`. `CountHistogram` keeps percentiles at most 1.6% high with exact max and total. `OperationMeter` meters named operations on a `WorkClock`: self and inclusive per call, self and calls per frame, logged as `[perf] op <name> ...` lines; a scope is one branch while the clock is off and about 300 instructions while on. Consumers own phases and their other lines. |
| Rotation blending | real, untested | `include/lucent/rotation.h`, `src/rotation.cpp` | `lucent::rotation::between` blends two 3x3 matrices by their polar decompositions: the rotation slerped along the shorter arc, the stretch linearly; nothing for a singular matrix or a mirror against a rotation. Consumers own the fixed-point encoding and the fallback. |
| URLs | real, tested | `include/lucent/url.h`, `src/url.cpp`, `tests/test_url.cpp` | `net::parse_url` splits an http, https, ws or wss URL into scheme, host, port and target; `Url::authority` is its Host header. |
| JSON reader | real, tested | `include/lucent/json.h`, `src/json.cpp`, `tests/test_json.cpp` | `json::parse` reads one RFC 8259 document into `json::Value` (numbers keep their text so integers read back exactly; strings must be UTF-8; nesting at most 64). Writing is `text::json_quote`. |
| Text primitives | real; case folding, `hex`, `from_hex` and `json_quote` tested, `trim` untested | `include/lucent/text.h`, `src/text.cpp`, `tests/test_text.cpp` | `ascii_lower` and `ascii_iequals` share deterministic ASCII-only case semantics for configuration tokens and ZIP names without a locale-sensitive transform; non-ASCII bytes remain unchanged. `trim` strips C-locale whitespace for config, file and header parsing. `json_quote` returns a JSON string literal escaped as JSON.stringify does (tested in `test_json`). `hex`/`from_hex` are the one hex codec (content digests, file-store names, Nostr keys). `counted` is a count with its English noun, singular only for one (tested). `utf8_to_utf16`/`utf16_to_utf8` convert between UTF-8 and UTF-16 code units, U+FFFD for malformed input (tested). |
| Wine prefix | real, tested | `include/lucent/wine_prefix.h`, `src/wine_prefix/`, `tests/test_wine_prefix.cpp` | Optional `lucent::wine_prefix` (`LUCENT_BUILD_WINE_PREFIX`), used by fumarole and openSU: a player's saves and games' settings stay where the games look when a prefix's Wine changes. `user_folders` (`steamuser` and the login name lead to one folder), `kind` (a prefix per processor beside the shared one, `users` and `ProgramData` shared; whether a build's next start updates a prefix), `registry` (HKCU game keys carried as text), `merge` (the newer file stays, the older is kept), `build_files` (a build's own system files, a PE file's processor). Works on files and never starts a Wine. |
| Last seconds of play | real, tested | `include/lucent/{jpeg,clip,clip_recorder}.h`, `src/jpeg_{encode,decode}.cpp`, `src/clip.cpp`, `src/clip_recorder.cpp`, `tests/test_clip.cpp` | `clip::Recorder` keeps the newest seconds of pictures (as JPEG, made on its own thread, none waited for) and sound under a byte limit; `clip.cpp` writes and reads them as an AVI with Motion JPEG, which ordinary players open. No other library, no copied code. |
| ZIP install extraction | real, tested | `include/lucent/zip.h`, `src/zip.cpp`, `src/zip_reader.{h,cpp}`, `src/zip_directory.{h,cpp}`, `src/zip_entry.{h,cpp}`, `tests/test_zip*.cpp` | Optional `lucent::zip` target uses zlib and is disabled by default for embedded consumers. The reader owns bounded random-access file/span I/O; the directory owner reads ordinary and ZIP64 records and validates metadata, names and aggregate budgets; the entry owner streams stored/deflate bytes and CRC; `zip.cpp` owns selection and failure-atomic publication. Filename selection and whole-archive extraction never map or buffer complete files or entries. The content-matcher span API retains its explicit per-entry buffer bound and one nested ZIP; `read_single_entry` reads a one-file archive into memory under the same entry bound. |
| Verification | real | `tests/`, `tools/check_cpp_quality.py`, `tools/check_source_structure.py` | Run through CTest in top-level builds |
| Pinned GTK runtime provisioning | Optional Linux dependency build owner | `dependencies/gtk.json`, `tools/gtk_runtime.py`, `tools/gtk_prerequisites.py`, `tests/test_gtk_runtime.py` | The immutable source contract and Meson/Ninja recipe build X11 and Wayland GTK into a consumer's `build/deps` prefix. Consumers acquire the declared Git revision and invoke the CLI through their locked Python interpreter; Lucent validates clean source identity, prerequisites, configured compiler/options, and installed prefix. It does not run tests or install system packages during provisioning. |
| Hosted native verification | target-neutral CI orchestration | `.github/workflows/ci.yml` | CMake/Ninja and CTest on each supported desktop host |

## Source tree

```text
include/lucent/  public configuration, content, logging, HTTP, touch, and ZIP interfaces
src/             one implementation translation unit per public subsystem
tests/           production-interface unit and loopback integration tests
tools/           non-mutating Python quality and structure gates
```

## Where is X?

- Read a typed environment value: `lucent::config` in `include/lucent/config.h`.
- Trim text or quote it as JSON: `lucent::text::trim` / `json_quote` in `include/lucent/text.h`.
- Read JSON: `lucent::json::parse` in `include/lucent/json.h`.
- Bytes as hex and back: `lucent::text::hex` / `from_hex` in `include/lucent/text.h`.
- A count with its noun ("1 game", "2 games"): `lucent::text::counted` in `include/lucent/text.h`.
- UTF-8 to UTF-16 and back (Windows and managed runtime strings): `lucent::text::utf8_to_utf16` / `utf16_to_utf8` in `include/lucent/text.h`.
- Define a program setting with a config file / environment / `--set` precedence: `lucent::cvar::Var<T>`
  in `include/lucent/cvar.hpp` (`lucent_cvar_*` in `cvar_c.h` from C).
- Hash file content without loading it all into memory: `lucent::content::sha256_file` in
  `include/lucent/content.h`.
- Select one local Linux file without blocking the host loop: `lucent::file_dialog::FileDialog`
  in `include/lucent/file_dialog.h`; call `poll()` from the main loop.
- Read a selected local file asynchronously within a consumer-defined byte budget:
  `lucent::file_read::FileRead` in `include/lucent/file_read.h`.
- Supply immutable local paths to native readers of in-memory content: `lucent::file_store::FileStore`
  in `include/lucent/file_store.h`; it publishes only completely written files and deletes owned paths
  at terminal teardown, without depending on a subsequent GLib iteration.
- Build the maintained GTK runtime used by native file adapters: the consumer provisions the exact
  source in `dependencies/gtk.json`, then invokes `tools/gtk_runtime.py --source PATH --build PATH
  --prefix PATH` with distinct sibling paths under its own `build/deps`. The caller's interpreter
  must provide locked Meson; the source is never downloaded, switched, or copied by this builder.
  The prefix supplies `lib/pkgconfig`, GTK/GDK shared libraries, headers, and compiled schemas.
  Consumers own runtime library selection plus `GSETTINGS_SCHEMA_DIR`/`XDG_DATA_DIRS` composition.
- Measure a cost no host load moves (instructions per thread or phase, percentiles of counts):
  `lucent::perf::ThreadWorkCounter`, `WorkClock` and `CountHistogram` in `include/lucent/thread_work_counter.h`,
  `work_clock.h`, `count_histogram.h`; per named operation, `OperationMeter` in `operation_meter.h`.
- Emit or capture a diagnostic: `lucent::log` in `include/lucent/log.h`.
- Blend two rotation matrices without shrinking a turn: `lucent::rotation::between` in
  `include/lucent/rotation.h`.
- Talk to a local debugging endpoint or control channel (Chrome DevTools and similar): `lucent::http::get_loopback`, `post_loopback`
  and `lucent::http::WebSocketClient` in `include/lucent/http_client.h`; serve a WebSocket from a
  `lucent::http::Server` handler with `lucent::http::websocket_upgrade` in `include/lucent/websocket.h`.
- Add a local interactive control channel: `lucent::http::Server` in `include/lucent/http.h`; the
  consumer supplies the route handler. `ListenScope::LocalNetwork` is for explicitly authenticated,
  user-visible sharing only; ordinary control channels use the default loopback scope.
- Stream a consumer-authorised local download: return `lucent::http::Response::file` from the
  `lucent::http::Server` handler. The consumer owns capability checks, path ownership, and offer
  lifetime; Lucent only frames and streams the already-authorised file.
- Connect two players from a pasted code, behind any NAT the direct paths cross:
  `lucent::p2p::Connector` in `include/lucent/p2p/connector.h`; then `ReliableLink` or the
  connection's path and `SessionKeys` for the session. The design is `docs/p2p.md`.
- Run that session in another process over a path only this one can open (ZeroTier):
  `lucent::p2p::PathBridge` in `include/lucent/p2p/path_bridge.h`.
- Put a LAN game's UDP in front of many connected friends: `lucent::p2p::VirtualLan` in
  `include/lucent/p2p/virtual_lan.h`.
- Run a deterministic game's frames under rollback netplay: `lucent::rollback::Session` in
  `include/lucent/rollback/session.h`; the design is `docs/rollback.md`.
- Seal or open one datagram with replay protection: `lucent::p2p::PacketSeal`/`PacketOpener` in
  `include/lucent/p2p/packet_seal.h`.
- A UDP socket, an IPv4 address, or the default gateway: `lucent::net::UdpSocket` in
  `include/lucent/udp_socket.h`, `lucent::net::Endpoint` in `include/lucent/ipv4.h`,
  `lucent::net::default_gateway` in `include/lucent/network_interfaces.h`.
- Ask a LAN device (a router) over plain HTTP: `lucent::http::fetch` in
  `include/lucent/http_client.h`.
- Send a LAN broadcast that reaches every network the host is on, a VPN or ZeroTier interface
  included, not only the default route's: `lucent::net::lan_broadcasts(ipv4_interfaces(error))` in
  `include/lucent/network_interfaces.h`.
- Route Android/SDL3 touch contacts into stable virtual-control zones: `lucent::touch::Router` in
  `include/lucent/touch.h`; the consumer supplies the layout, safe-area policy, and action mapping.
- Resolve a per-application user-data directory: `lucent::platform::user_data_directory` in
  `include/lucent/platform.h`, or the C wrappers in `include/lucent/platform_c.h`. Per-OS data,
  cache, state (logs) and runtime directories from a supplied `Environment`:
  `resolve_data_directory`, `resolve_cache_directory`, `resolve_state_directory`,
  `resolve_runtime_directory` in the same header.
- Replace a file atomically (temporary sibling, flush, rename): `lucent::platform::write_file_atomically`
  in `include/lucent/platform.h`; `cvar::save_file` writes through it.
- Extract a user-selected ZIP install safely: `lucent::zip::extract_unique_install` in
  `include/lucent/zip.h` searches direct entries and one nested ZIP through a consumer-owned content
  matcher, then atomically publishes the archive level containing the unique match. Use
  `extract_archive` when discovery is not needed; symbolic links are made after every file, and an archive
  with one that could lead out is refused (`stays_inside` in `src/zip.cpp`, `tests/test_zip_links.cpp`); `extract_install` remains the exact-basename
  convenience path.
- Keep and save the last seconds of play: `lucent::clip::Recorder` in `include/lucent/clip_recorder.h`; one picture by itself with
  `lucent::jpeg::encode` and `decode` in `include/lucent/jpeg.h`.
