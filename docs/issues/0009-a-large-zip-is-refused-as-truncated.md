---
id: 0009
title: A ZIP with ZIP64 records is refused as truncated
status: resolved
symptom: a whole install archive over 2 GB is refused with "archive central directory is truncated"
state_items: [S009]
tags: [zip]
created: 2026-12-29
updated: 2026-12-29
---

# A ZIP with ZIP64 records is refused as truncated

Found by X-Men Legends II's setup (2026-12-29): a 2.3 GB archive of the install, made with Python's zipfile.

Cause: `src/zip_directory.cpp:entries` took the central directory to end at the end record. An archiver that writes ZIP64
puts its own end record and a locator between the two, and does so for a large archive whether or not a value needs 64
bits. Archives whose values did need them were refused outright.

Fix: `find_directory` looks for the locator before the end record and `read_zip64_end` takes the directory's place, size
and count from the record it points to; the older fields must be the same or say that the value stands elsewhere.
`read_zip64_entry` takes an entry's sizes and offset from its extra field, in the central directory and in the local
header. The caller's limits apply to the 64-bit values. `tests/test_zip64.cpp` makes small archives of each layout.
