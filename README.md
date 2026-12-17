# World-of-Gnome

2D multiplayer RPG where you can build and destroy the world. **Linux only** (for now).

- Wiki: https://github.com/Bob-Z/World-of-Gnome/wiki
- Developer/agent notes: see [`AGENTS.md`](AGENTS.md)

## Videos

[![Gameplay](https://img.youtube.com/vi/FhElI_lLDes/0.jpg)](https://www.youtube.com/watch?v=FhElI_lLDes)
[![Gameplay](https://img.youtube.com/vi/vWoeDwdbx6U/0.jpg)](https://www.youtube.com/watch?v=vWoeDwdbx6U)
[![Gameplay](https://img.youtube.com/vi/bC2CPYGwbZc/0.jpg)](https://www.youtube.com/watch?v=bC2CPYGwbZc)
[![Gameplay](https://img.youtube.com/vi/yZlBtDUhZjI/0.jpg)](https://www.youtube.com/watch?v=yZlBtDUhZjI)

## Requirements (typical)

Build deps (names vary by distro): CMake, Ninja (or Make), a C++17 toolchain, pkg-config, SDL2/SDL2_net/SDL2_mixer/SDL2_ttf, Lua 5.5 (or compatible per CMake fallbacks in some parts), Protobuf, nlohmann-json, OpenSSL (libcrypto), ICU (`icu-uc`, for SASLprep), FFmpeg dev libs, libpng, libzip, libgif, plus the git submodule `code/sdl_item`.

Initialize submodules after clone:

```bash
git submodule update --init --recursive
```

## Build

From the repo root:

```bash
cmake -S code -B build -G Ninja
cmake --build build
```

Binaries (common layout): `build/server/bin/wog_server`, `build/client/bin/wog_client`.

## Run

Runtime data is stored under `~/.config/wog/server` and `~/.config/wog/client` (created as needed). The client fetches missing data files from the server on demand.

**Server** (example):

```bash
./build/server/bin/wog_server -l developer
```

Default port is **42520** (see `code/common/const.h`). Useful flags: `-o <port>`, `-i <base_dir>`, `-n` (disable NPCs), `-f`/`-F` log filters.

**Client** (example):

```bash
./build/client/bin/wog_client -l developer -u <username> -i <server_ip>
```

Common flags: `-o <port>`, `-p <password>`, `-c <character>`, `-a` (auto-login). The client needs a display for normal play; see headless testing below.

### Auto-map mode

When the server data root contains a `server.json` with a valid `auto_map`
object, e.g.

```json
{ "auto_map": { "map_size": 32, "create_map_script": "create_map.lua" } }
```

the server generates maps on demand. Maps are named `M<X>_<Y>_<Z>`. Whenever a
player or NPC appears on a map, the server makes sure that map and its eight
surrounding maps exist, creating missing ones with the configured Lua script
(which currently picks randomly among the `script/set_map_*.lua` terrains). The
client is notified at connection time and draws the character's map together
with those eight neighbours.

### Login authentication

Login uses **SCRAM-SHA-256** (no channel binding). The password is not sent over the network; the client and server exchange a fresh challenge and a proof. Accounts in `passwd/<user>` contain a per-user salt, iteration count, `stored_key`, and `server_key`, rather than a reusable password. Existing `{"password": "..."}` files are converted automatically on that user's first login. A legacy `password` value can also be used to create a verifier, but it is removed from the account JSON after a successful conversion.

SCRAM protects the reusable password from passive disclosure. It does **not** encrypt the rest of the game traffic or provide active-man-in-the-middle protection without TLS channel binding; transport encryption is still required for a hostile network.

## Testing

- Unit/integration tests (CTest): from repo root after build, run `ctest --test-dir build --output-on-failure` (or `cd build && ctest`).

## Headless client (no display)

Useful for scripted checks:

```bash
printf 'quit\n' | ./build/client/bin/wog_client -l developer -H -E
```

See `AGENTS.md` (Verification section) for event syntax, `-D` dump UI, and `-r` recording/replay.

## Contributing

- Follow existing code style and patterns; prefer small, focused changes.
- Run `ctest --test-dir build` before opening a PR when feasible.
- See [`AGENTS.md`](AGENTS.md) for build gotchas, logging conventions, and headless/testing details.
