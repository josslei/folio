# Phase 4.4b browsing verification

**Status:** scoped implementation verification on macOS, Debug. This does not
complete the remaining editor, maintenance, reconnection or recovery work in 4.4b.
The [browsing contract](../../contracts/browsing.md) owns current behavior.

## Changes and evidence

- Generic non-Navigable ListView with configurable columns, adaptive widths,
  activation callbacks and clipped visible-row rendering; Explorers retain domain
  behavior and own the interaction payload.
- Exact/Resume declarations, default Forward discard and explicit cursor-switch
  preservation. History traversal does not copy unrelated entries; Back restores
  its exact Location even when destination remembered state is newer.
- Session Slots consume state on reconstruction. Integration coverage destroys
  and reconstructs the Browser composition, checks restored Explorer Location,
  and checks that saved paths do not retain the session through factory cycles.
- Hosting failure returns consumed state through normal instance destruction and
  leaves committed navigation/History unchanged.
- Root/Directory metadata Browse, Directory highlight versus Enter, Structural Up
  selecting the exited Directory, and fallback from missing remembered entries
  or Directory scopes. Cursor movement does not requery unchanged scope contents.
- Existing asynchronous result relevance, tab mouse/focus, native IPC, Storage,
  and lifecycle checks remain in the non-resource-limit suite.

## Commands and results

```sh
cmake --build build --config Debug --parallel 6
ctest --test-dir build -C Debug -LE resource_limits --parallel 6 --output-on-failure
python3 scripts/check_docs.py
git diff --check
git diff --cached --check
```

Build passed; all 513 tests passed in the final non-resource-limit run. Changed
C++ files also passed `clang-format --dry-run --Werror`. Documentation links and
both whitespace checks passed. Native socket tests initially could not create
Backend endpoints in the sandbox; the suite passed when run outside that socket
restriction. No staging, commit, push or history changes were performed.

## Limits

This is macOS native execution, not Linux/Windows runtime verification. Resource-
limit tests and interactive terminal latency benchmarks were not run. Performance
coverage checks bounded visible-row work and History-copy counts, not elapsed UI
latency. A dedicated History Back binding remains undecided and unimplemented;
no Forward shortcut is required. Column display priorities and Record View/Edit
Pages remain deferred.
