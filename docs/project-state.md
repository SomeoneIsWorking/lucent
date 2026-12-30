# Project state

## Comparison baseline

The baseline is each native application independently reimplementing logging, configuration, user-data
paths, local HTTP transport, safe archive import, and touch routing. Lucent provides those
title-neutral runtime capabilities once, with bounded behavior and tested ownership boundaries.

## Current focus

S016 on Windows and Android is the current focus, beside S017.

## Capability inventory

| ID | Capability or outcome | State | Factual dependency | Goals |
| --- | --- | --- | --- | --- |
| S001 | One channel-based logger provides configurable portable process diagnostics | verified | — | G001 |
| S002 | Applications resolve and create private OS-native user-data directories | verified | — | G001 |
| S003 | A bounded local HTTP server owns request parsing, framing, concurrency, scope, and lifecycle | verified | — | G001 |
| S004 | Streaming content identity validates player-owned files without loading them completely into memory | verified | S002 | G001 |
| S005 | Platform-neutral multi-touch routing owns contact capture, zones, and cancellation | verified | — | G001 |
| S007 | HTTP responses stream bounded files without loading complete media into memory | verified | S003 | G001 |
| S008 | Typed configuration reads named application settings from portable process inputs | verified | — | G001 |
| S009 | Bounded ZIP discovery and extraction safely imports exactly one selected payload | verified | S002, S004 | G001 |
| S010 | Native CMake and CTest verification runs on supported desktop hosts without game assets | verified | S001, S002, S003, S004, S005, S007, S008, S009 | G001 |
| S011 | Linux applications select one local file asynchronously through a native GTK chooser | partial | — | G001 |
| S012 | Linux applications read regular files asynchronously within a strict byte budget | verified | — | G001 |
| S013 | Linux applications stage immutable binary backing files asynchronously with bounded lifetime storage | verified | S002 | G001 |
| S014 | Programs measure their cost in units host load does not move: per-thread instructions or CPU time, summed across handoff threads, with count percentiles | verified | — | G001 |
| S015 | Two players connect by a pasted code over direct UDP: STUN, NAT-PMP, UPnP, a reply code and hole punching, then an authenticated handshake and reliable link | verified: `ctest -R p2p`, and openSU plays on it (openSU 4029764a) through every `tools.nat_lab` case, symmetric NATs failing as expected and `zerotier` connecting over a ZeroTier interface | S003 | G001 |
| S016 | Embedded ZeroTier joins a controller-less ad-hoc network in-process and connects players whose direct paths fail | partial (Linux, Windows and Android shown; macOS CI-only, as no Mac is at hand): `ctest -R zerotier` connects two processes over ZeroTier alone through a lab root, about 2 s from a pasted code with warm nodes, and refuses a stranger; openSU (87afc561) plays a game through `tools.nat_lab zerotier-embedded`, symmetric NATs on both sides, its runner over `PathBridge`; on Windows, `lucent_p2p_zerotier_tests --friend-runner wine` seats an llvm-mingw build of the peer (static OpenSSL and libzt 9932062 from xmen2's `tools/windows_deps.py`) under Wine 11.20 as the friend: it joins a Linux host by code over ZeroTier alone 1.9 s after pasting it, the keys agree and the stranger is refused (2026-11-12); on Android, openSU b9671536's x86_64 APK on an API 35 emulator hosts Play online with no STUN answer and only its emulator NAT address in the code, and a hidden desktop openSU joins by that code through a lab root on the LAN, `connected over ZeroTier` 12 s after its node started; the game itself is then refused, as openSU refuses two mGBA builds that differ (2026-11-12) | S015 | G001 |
| S017 | Lobbies are published and listed on Nostr relays, with a self-hosted lobby and Firebase as config changes away | partial (Firebase not yet on the user's own project; a live public relay not run since listings carry a contact instead of an invite): openSU (031172e0) lists a game by its typed name and seats a friend from Settings › Play online › Find a public game through `tools.nat_lab lobby` on a lab relay, a third reader's raw events holding no code, secret or lab address (2026-11-12); a listing holds only a contact key, and a seat is a sealed ask and a sealed invite (`LobbyHost`, `LobbyGuest`); `ctest -R "nostr|lobby|firebase|letter|crypto|schnorr"` covers the RFC and BIP-340 vectors, a foreign-signed event, letters, the lab relay, the three directories and the board, and the Firebase emulator passes again under the new rules (2026-11-12); live, a lobby published to the five default relays is listed by a second key and gone after withdraw, `lucent_lobby_server` on a LAN address does the same for two `HttpDirectory`s, and `lucent_p2p_firebase_directory_tests --emulator` passes on the Firebase Local Emulator Suite (firebase-tools 15.22.4) under `firebase_rules_json()`: a forged write and an unauthenticated read are refused (2026-11-11) | S015 | G001 |
| S018 | One title-neutral rollback engine runs a game's session over the transport | partial (two-player LF2 only; psxport's four-player Crash Bash not yet): `ctest -R rollback` matches lockstep on two mesh and four star peers over lossy, jittery links with rewinds, reports a drift at its frame and stalls a peer that hears nothing (`docs/rollback.md`); LF2 (lf2 816f7ec, Lucent 26004e4) plays two instances in rootless network namespaces with different pad scripts over netem 60±20 ms and 10% loss, about 100–200 frames resimulated per peer, equal final hashes and no `Desynced` in 6 of 6 runs, and rewinds over ZeroTier through `lucent_zerotier_root` too (2026-11-12) | S015 | G001 |
| S019 | Browser builds connect over WebRTC data channels | missing (plan 0006) | S015 | G001 |
| S020 | Two players meet from one code, the friend's reply carried to the host by public Nostr relays that can neither read nor forge it | partial (not yet shown between two real networks): `ctest -R "rendezvous|tls_stream"` covers hostile relays, strangers, replays, a spent invite and two connectors meeting by a carried reply; four of the five default relays carry one live (`docs/p2p.md`, 2026-12-22) | S015 | G001 |
| S021 | A player's saves and games' settings stay where the games look when a Wine prefix changes its Wine | partial (not yet run on a Mac through this module): `ctest -R wine_prefix`; moved from fumarole 22466a6, whose own prefix tests run on it, and a registry started this way kept its key through a real Wine's first start (2026-12-25) | — | G001 |
| S022 | One rule says which input device plays for which player, during play too | partial: `ctest -R player_devices`; no game uses it yet (Borderlands 2 plan 0051, X-Men Legends II plan 0266) | — | G001 |
| S023 | A program keeps its last seconds of picture and sound for a bug report, cheaply enough for a phone, and writes and reads them as one ordinary video file; a report names it with the `recording` role | partial (no game uses it yet; first Fantastic Quest, its plan 0304): `ctest -R clip`, also with the address and undefined-behaviour sanitizers; another JPEG reader gets the same pixels (2026-12-29) | — | G001 |
| S024 | A log or bug report leaves the computer without the user's name, home folder or computer name | partial (macOS and Android unrun, AVPE's saved Linux and Wine reports held neither name nor home folder): `ctest -R "privacy\|bug_report"`; the same test ran under Wine, where the outer system's home was found too | — | G001 |

## Capability details

### S001 — Logging

Evidence: production log and channel APIs have focused portability, sink, and formatting tests in the
normal C++ suite.

### S002 — User-data paths

Evidence: `platform` resolves per-application storage using native platform conventions and tests
private-directory creation and portability behavior.

### S003 — Local HTTP control transport

Evidence: the server implements bounded loopback and explicit opt-in local-network scope, request
parsing, response framing, concurrent dispatch, and lifecycle in one shared owner with production tests.

### S004 — Content identity

Evidence: production content APIs stream digests and validate measured identity without requiring a
whole-file allocation.

### S005 — Touch routing

Evidence: the title-neutral router and its tests cover zones, multi-touch capture, motion, release,
and cancellation while leaving platform events and game actions to consumers.

### S007 — Streaming file responses

Evidence: `lucent::http::Response::file` opens a consumer-authorised file only when the handler
returns it, frames its exact length, and streams it through the existing bounded response path in
64 KiB blocks. `lucent_http_tests` writes a 128 KiB binary with non-text bytes, fetches it through
the shipping server, and compares the complete response body byte-for-byte.

### S008 — Typed configuration

Evidence: the production config API and its tests cover typed values, defaults, and portable
environment-name handling.

### S009 — Safe ZIP imports

Evidence: production ZIP APIs have controls for file/span archives, traversal, entry and size
bounds, exact candidate selection, staging, promotion, and rejection cleanup. Filename selection
and whole-archive extraction use at most 64 KiB per physical read/output chunk, with bounded
metadata reads and no whole-file mapping or expanded-entry allocation. The native streaming test
passes 21 checks, including stored/deflate multi-chunk output, CRC corruption, output failures,
backing-file truncation, and extracting a sparse archive whose central directory is beyond 1.5 GiB
while reading less than 128 KiB of its metadata and payload. The existing content matcher retains
its complete-entry span contract under max_entry_bytes; it is not the constant-buffer API.
Archives with ZIP64 records are read, also when the sizes stand only there (`tests/test_zip64.cpp`).

### S010 — Hosted native verification

The workflow configures and builds Lucent with CMake/Ninja, then runs the production CTest suite on
Linux x64 and arm64, Windows x64, and macOS Intel and arm64. The Windows matrix intentionally builds
the core target without the optional zlib-backed ZIP target because the workflow has no pinned native
zlib dependency; Linux and macOS exercise the ZIP target.

Evidence: run 41717423899 at 33b49db passes all five jobs, including clang-tidy against Apple's libc++
and Windows' STL and the small-stack hashing thread on arm64 Linux.
Android application Java is intentionally outside Lucent. The shared `android-port` repository owns the
framework and build/package boundary for consuming ports.

### S011 — Linux native file chooser

Evidence: optional `lucent::file_dialog` builds against GTK3 without adding dependencies to core.
`lucent_file_dialog_tests` drives the real GTK native chooser's fallback window in an isolated Xvfb
display and verifies exact-file selection, native and programmatic cancellation, busy-request refusal,
close suppression, callback reopening/self-destruction, and pending-owner teardown. A separate
missing-display process verifies explicit deferred initialization failure.
Independent X11 connections verify chooser windows are unmapped immediately after completion or
close, without another GTK iteration; native teardown explicitly flushes queued window-system work.

The GTK fork in `dependencies/gtk.json` corrects immediate child visibility at
reveal start and late child insertion without changing animation timing. Its
four lifecycle regressions and twelve existing sizing cases pass; upstream
3.24.52 fails both immediate-reveal and late-insertion regressions. The unchanged
30-event XTest corpus lost all 13 characters with 28 criticals against upstream;
the installed fork preserves all text with zero criticals at the same capped
two-iteration/60 Hz dispatch. `tools/gtk_runtime.py` cold-built the pinned source
with Clang 22.1.8, X11 and Wayland enabled, through the consumer's locked Meson
1.11.1 environment. Fifteen provisioning tests supplement the passing 18-test CTest
gate. A warm invocation without compiler environment overrides retains the configured
Clang toolchain and performs no compilations; explicit changes remain refused.
Consumers must select this prefix; arbitrary system GTK is not covered by
the corrected keyboard-lifecycle evidence.

Gap: the desktop-portal presentation has not been exercised. Linux CI enables the optional target;
its hosted result remains pending. Windows/macOS pickers are unsupported; Android application selection belongs to the separate shared
`android-port` framework.

### S012 — Linux bounded asynchronous file reads

Evidence: `lucent_file_read_tests` exercises the production GIO reader with exact-limit 128 KiB
binary content, empty files with zero-byte budgets, oversize and missing inputs, directories/FIFOs,
invalid paths/limits, cancellation, and destroyed owners. A regular procfs file with zero reported
size proves the read-time max+1 refusal independently of metadata-size checks. Errors discard all
partial bytes; cancelled callbacks retain internal state only, never the reader or consumer.
The descriptor-open discriminator swaps a regular path to a FIFO at the syscall boundary and proves
nonblocking refusal plus descriptor closure. Replacing a regular pathname after open also proves
reads retain the original validated descriptor rather than reopen the substituted path.

### S013 — Immutable asynchronous backing files

Evidence: `lucent_file_store_tests` stages binary NUL/invalid-UTF8 content through the production GIO
worker and verifies byte equality, distinct immutable paths, aggregate count/byte refusal, invalid
suffix and concurrent-request rejection, failure reservation rollback, trusted `0755` parents with
private `0700` children and read-only `0400` files, unsafe/symlink-parent refusal, and store isolation.
The worker seams exercise disk-write failure, cancellation during a real partial write, and failed
output removal: further staging is refused without adding files, while terminal cleanup retries removal.
A fresh subprocess publishes one file, starts another, and returns without further GLib pumping;
terminal destruction drains and cleans all owned output before the process exits.

### S014 — Load-independent cost

Evidence: `lucent_perf_tests` checks exact percentiles below 64, a p99 within the 1.6% bucket bound
with exact max and total, a counter that advances over work, and a `WorkClock` that adds a second
thread's work across a mutex handoff. psxport meters Spyro 1 with it: three runs of one binary at
host load 6-22 agreed within 0.064% per CPU phase and exactly on GPU counts.
