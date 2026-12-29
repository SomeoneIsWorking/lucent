# Lucent guidance

Lucent owns small C++20 infrastructure that several projects would otherwise reimplement. Its core
is dependency-free; optional `lucent::zip` adds zlib-backed archive extraction and optional Linux
`lucent::file_dialog` adds GTK3/GIO.

- `config` owns typed, cached environment configuration.
- `cvar` owns layered configuration variables: a compiled default overridden by a `name = value`
  file, then the environment (via `config`) or an explicit `--set`, then a runtime set. Consumers define `Var<T>`
  globals and register them; C code reads them through `cvar_c.h`. Persistence policy (which file,
  where) stays with the consumer.
- `log` owns all process diagnostics and sinks.
- `perf` (`thread_work_counter`, `work_clock`, `count_histogram`, `operation_meter`) owns
  load-independent cost units: a thread's user-space instructions retired (thread CPU time where no
  counter opens), their sum across threads that hand off, constant-memory count percentiles, and
  named per-operation scopes with their run-end lines. Consumers own phases, which operations they
  name, and their other report lines; the method is re-harness's `perf-units` skill.
- `http` owns bounded loopback transport, request parsing, response framing, and server lifecycle.
  Consumers own routes and domain behavior; game input, renderer probes, and application state do
  not belong in Lucent.
- `line_socket` owns a local Unix-socket channel of newline-delimited messages (JSON lines): its
  0600 file, framing, line/peer/backlog bounds and non-blocking polling from the owner's loop.
  Consumers own what the lines say.
- `network_interfaces` owns host IPv4 interface enumeration (address, netmask, broadcast,
  flags), the default gateway, and the rule for which broadcast addresses reach every LAN.
  `udp_socket` and `ipv4` own the IPv4 UDP socket and address type.
- `online` (optional, `LUCENT_BUILD_ONLINE`, OpenSSL libcrypto and libssl; on by default only in
  Lucent's own build) owns peer-to-peer transport in `lucent::p2p`: codes, NAT traversal, the
  authenticated handshake, the reliable link, TLS, a LAN game's virtual LAN, and lobby directories
  on Nostr relays, a self-hosted `lucent_lobby_server` or Firebase (`docs/p2p.md`, plan
  `docs/plans/0006-online-framework.md`). `lucent_zerotier_root` is a ZeroTier lab's own root.
- `rollback` owns rollback netplay for a deterministic game (`docs/rollback.md`).
  Consumers own message kinds and caps, wording, patience and UI.
- `touch` owns platform-neutral contact-to-zone capture, multi-touch routing, and cancellation.
  Android/SDL3 shells own event acquisition, safe-area layout, and conversion from zone IDs to game
  actions; do not put title-specific controls in Lucent.
- `player_devices` owns which input device plays for which player on one machine: places, trades, unplugged devices, what
  Start on a device means, and the places worth saving. Consumers own device ids and events, the page that shows it, the
  question's wording, settings files, and whether a player is in the game.
- `platform` owns portable per-application user-data directory resolution and private directory
  creation. Its Android consumer provides the app-private root through the C ABI; the separate shared android-port framework owns persisted SAF
  read grants plus bounded private staging and promotion; consumers own setup wording, install
  validation, archive policy, and the decision to promote after validation.
- `bug_report` owns one bug report as a folder: its content, `report.json` and `README.md`, and the
  draft's lifecycle. Consumers own the hotkey, freezing, what they capture, the form and where
  reports live.
- `privacy` owns taking the user's name, home folder and computer name out of a text. Every log and report that leaves the
  computer goes through it; `Draft::attach_text` does so by itself. Consumers own what else is private, such as a disc's file name.
- `content` owns dependency-free streaming content digests. Consumers own the expected identity and
  complete-install policy.
- `file_dialog` owns one asynchronous Linux native file selection and its cancellation lifetime.
  `file_read` separately owns bounded GIO regular-file reads. Consumers poll these main-thread
  owners and retain file interpretation, validation, selection wording, and publication policy.
- `file_store` owns asynchronous immutable backing files under a caller-supplied trusted parent,
  aggregate byte/count budgets, private child ownership, and terminal cleanup after consumers have
  released their native file handles. It does not own media formats or player policy.
- `wine_prefix` (optional, `LUCENT_BUILD_WINE_PREFIX`) owns what keeps a player's saves and games' settings in place
  when a Wine prefix changes its Wine. Consumers own which prefix and Wine a game gets, and starting them.
- `zip` owns safe ZIP entry discovery, bounded extraction, and exactly-one candidate selection for
  user-provided install archives. Consumers supply the destination and title-specific filename or
  content-identity matcher; game-specific archive layouts and validation do not belong in Lucent.

Full quality check: `python3 tools/check_cpp_quality.py build`. Tests: `ctest --test-dir build`.
`zerotier` (optional, `LUCENT_BUILD_ZEROTIER`, needs `online`; on by default only in Lucent's own
build) is the embedded ZeroTier backend a game links to opt in.

Focused online tests: `ctest --test-dir build/agent -R p2p`; rollback: `-R rollback`. The Firebase
directory on the Local Emulator Suite: `lucent_p2p_firebase_directory_tests --rules` gives the rules
file, then `--emulator http://127.0.0.1:9000 http://127.0.0.1:9099 <project>-default-rtdb`. The zerotier target finds libzt (revision
in `docs/p2p.md`) through `CMAKE_PREFIX_PATH`; the agent tree uses
`~/.local/share/lucent-thirdparty/libzt-<revision>-<compiler>`. The ZeroTier test needs `unshare` and `ip`.
