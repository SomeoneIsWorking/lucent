---
id: 7
title: The static check fails on the newer clang-tidy
status: open
symptom: ctest cpp_quality fails with 17 findings in 15 files, most of them bugprone-signed-bitwise.
tags: build, quality
created: 2026-12-22
updated: 2026-12-22
---

Seen 2026-12-22 on Fedora with this machine's clang-tidy, once the drifted formatting that had stopped the
check before it reached the code was put right.

- 12 `bugprone-signed-bitwise`, 3 `performance-faster-string-find` (a one-character string appended),
  1 `bugprone-easily-swappable-parameters`, and 1 deprecation: OpenSSL 4 deprecates `SSL_set1_host`
  (`src/p2p/tls_stream.cpp`), which verifies the server's name, so its replacement must be shown to refuse
  a certificate of another name.
- List them: `ctest --test-dir build/agent -R '^cpp_quality$' --output-on-failure`.

2026-12-22: `SSL_set1_host` is gone; the name goes into the connection's verify parameters, and
`lucent_p2p_tls_stream_tests` refuses a certificate of another name. 15 findings are left, none in
`connector`, `rendezvous`, `nostr` or `tls_stream`.
