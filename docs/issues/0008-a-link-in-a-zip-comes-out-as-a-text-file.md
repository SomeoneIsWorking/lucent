---
id: 0008
title: A symbolic link in a ZIP comes out as a small text file
status: investigating
symptom: an unpacked .app that holds a link fails codesign --verify; self-update says macOS refuses the new version's own signature
state_items: []
tags: [zip, macos]
created: 2026-12-25
updated: 2026-12-25
---

# A symbolic link in a ZIP comes out as a small text file

Found by zelda3d-revamped's Mac update test (2026-12-25, a Mac), passed on by the coordinator. `extract_archive` writes
the link's target as the content of a regular file.

Wanted: a link whose target stays inside the unpacked folder is made; an absolute one, one that leaves the folder and one
that goes through another link are refused. An archive's content is untrusted.
