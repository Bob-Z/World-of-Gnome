# Functional tests

Python-based functional test framework for World-of-Gnome.

It runs `wog_server` and one or more `wog_client` instances against the demo
data sets, feeds client input through `-E`, and reports failures on:

- non-zero exit / crash (signal)
- unexpected logs (ERR/ERR_* lines marked with the engine's red error prefix,
  or crash signatures like ASan/assert)

It also validates each JSON and Lua data file in every demo (JSON parse +
`luac -p` syntax check) to cover the "test each data files (JSON and LUA) of
each demo" goal.

## Usage

```bash
# List demos and discovered scenarios
python3 -m functional_tests --list

# Run data validation only (no server/client needed)
python3 -m functional_tests --skip-functional

# Run full functional tests (headless clients, default)
python3 -m functional_tests

# Run in parallel (4 jobs, ports 42520-42523)
python3 -m functional_tests -j 4

# Run a single demo
python3 -m functional_tests --demo demo01

# Run with a visible client window (no -H)
python3 -m functional_tests --demo demo01 --no-headless

# Test every playable character (one client run per character)
python3 -m functional_tests --demo demo01 --all-characters

# Keep logs for inspection
python3 -m functional_tests --demo demo01 --keep-work-dir --work-dir /tmp/wog-func

# Ignore a known-benign log pattern (substring match)
python3 -m functional_tests --ignore-log "Socket closed on server side."
```

## Notes

- Server/client port is configurable (`-o/--port` on both binaries). The
  framework uses `--port` as the base port (default `42520`) and assigns
  `base_port + slot` per parallel job.
- Functional runs can execute in parallel with `--jobs N` (each job uses its
  own server instance, port, and isolated HOME/work dir).
- Client runs are isolated by giving each process its own `HOME` (so
  `~/.config/wog/client` does not conflict).
- Default client command script (via `-E`): wait, press Return to submit the
  prefilled login, wait for the character/map to load, then quit.
- Lua syntax checking auto-detects `luac5.5`/`luac` on PATH; override with
  `--luac`.
