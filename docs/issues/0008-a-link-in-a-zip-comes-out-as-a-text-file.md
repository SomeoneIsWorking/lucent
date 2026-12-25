---
id: 0008
title: A symbolic link in a ZIP comes out as a small text file
status: resolved
symptom: an unpacked .app that holds a link fails codesign --verify; self-update says macOS refuses the new version's own signature
state_items: []
tags: [zip, macos]
created: 2026-12-25
updated: 2026-12-25
---

# A symbolic link in a ZIP comes out as a small text file

Found by zelda3d-revamped's Mac update test (2026-12-25, a Mac), passed on by the coordinator. `extract_archive` writes
the link's target as the content of a regular file.

Cause: `src/zip.cpp:write_entries` wrote every entry with an output stream; nothing read the Unix mode in the central
directory, which is what marks a link.

Fix: `src/zip_directory.cpp:is_link` reads the mode, and `write_entries` makes the links once every file is there, so
nothing is written through one. `stays_inside` takes a target only when it is relative and its ".." come before any name
and climb no higher than the unpacked folder: the folders above a link are real ones. ".." behind a name is refused, as
that name may be another link. A link that leads to a checked link is taken, because every framework has that
(`F -> Versions/Current/F`, `Current -> A`). `tests/test_zip_links.cpp` has both and the ways out. A link is never
matched as a game file. Windows without the right to make links refuses such an archive.

Wanted: a link whose target stays inside the unpacked folder is made; an absolute one, one that leaves the folder and one
that goes through another link are refused. An archive's content is untrusted.
