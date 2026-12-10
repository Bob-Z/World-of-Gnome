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

Build deps (names vary by distro): CMake, Ninja (or Make), a C++17 toolchain, pkg-config, SDL2/SDL2_net/SDL2_mixer/SDL2_ttf, Lua 5.5 (or compatible per CMake fallbacks in some parts), Protobuf, nlohmann-json, FFmpeg dev libs, libpng, libzip, libgif, plus the git submodule `code/sdl_item`.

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
