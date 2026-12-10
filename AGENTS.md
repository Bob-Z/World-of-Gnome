# AGENTS.md

Compact orientation for agents working on World-of-Gnome (2D multiplayer RPG, Linux only).

## Build

- CMake project rooted at `code/`; build directory is `build/` (pre-configured in this repo).
  Built binaries: `build/client/bin/wog_client`, `build/server/bin/wog_server`, and shared libs under `build/common/bin/` (plus other `bin/<config>` outputs per CMake settings).
- Configure: `cmake -S code -B build`. Build: `ninja -C build` (or `cmake --build build`).
- CMake minimum required is `3.10` (see top-level `code/CMakeLists.txt` and subdirs).
- Dependencies (via `find_package`/`pkg_search_module` in CMake): SDL2, SDL2_net, SDL2_mixer, SDL2_ttf, Lua (pkg-config `lua5.5`, with fallbacks in tests), Protobuf, nlohmann_json >= 3.2.0, and the git submodule `code/sdl_item` (must be initialized). libconfig is not used (JSON via `DataManager`/nlohmann_json).
- Generated protobuf: `code/common/proto/wog.proto` -> `build/common/proto/wog.pb.{h,cc}` (`PROTOBUF_GENERATE_CPP`); include generated headers from `${CMAKE_BINARY_DIR}/common/proto`.

## Entry points

- Server: `code/server/main_server.cpp` -> target `wog_server`.
- Client: `code/client/main_client.cpp` -> target `wog_client` (SDL GUI; needs a display unless using headless test mode).
- Shared library `common` is linked by both client and server (and by tests).

## Running (use `-l developer` unless noted)

- Server: `./build/server/bin/wog_server -l developer` — starts and logs `Waiting for connections on port: 42520` (default `PORT` 42520 in `code/common/const.h`). Runs until killed. Common flags: `-o <port>`, `-i <base_dir>`, `-n` (disable NPCs), plus `-f/-F` log filters.
- Client: `./build/client/bin/wog_client -l developer -u <user> -i <server ip>` (plus typically `-o <port>` if not default). Requires a display (SDL) unless run headless. Notable flags include `-p` (pass), `-c` (character), `-a` (auto-login), and testing/recording flags below.

## Gotchas

- `entry_*` helpers in `code/common/entry.cpp` take the key path as `const std::vector<std::string>&` (e.g. `{ KEY_A, KEY_B }`). Prefer `DataManager::tryGet<T>()` for optional keys: it returns false silently on missing key or type mismatch (no error log).
- Logging is std::string-based: `LOG`/`ERR` (developer), `LOG_DESIGN`/`ERR_DESIGN`, `LOG_USER`/`ERR_USER`. Build messages with `+` and `std::to_string(...)`. No printf-style `wlog`/`werr`/varargs `log_print`.
- Lua 5.5 via `lua.hpp`. `luaL_checkinteger` rejects non-integral floats in 5.5, so bindings that previously used `luaL_checkint` may use `(int)luaL_checknumber` to preserve truncating behavior (e.g. draw scripts passing floats). In `lua_execute_script`, every failed `luaL_loadfile`/`lua_pcall` must pop the error object from the stack to avoid heap corruption (on-demand fetch can cause frequent load failures).
- A `TCPsocket` should only be closed by the thread blocked in `SDLNet_TCP_Recv()` on it; `Connection::closeSocket(isData)` checks the registered reader thread and may no-op if called from elsewhere. Client receive threads close only their own sockets; OS reclaims anything still open at process exit.
- Runtime data lives under `~/.config/wog/{server,client}` (`base_directory`) by default (server may override with `-i`). Data files are JSON. Client starts with an empty data dir: `DataManagerClient` overrides `requestMissingFile()` so missing files are fetched from the server on demand — do not pre-populate client runtime JSON.

## Verification

- Tests: CTest targets are defined in `code/tests/CMakeLists.txt` (e.g. `datamanager`, `network_frame`, `connection`, `context_lifecycle`). Run all tests from the build tree, e.g. `ctest --test-dir build` or `cd build && ctest` (or `ninja -C build test`). No lint/typecheck targets are configured in CMake.
- Manual/client checks: use headless mode for non-GUI runs.
- Headless: `-H`/`--headless` stubs SDL video/audio/font paths so `wog_client` can run without a display. Combine with `-E`/`--events` to feed synthetic SDL events on stdin, optionally `-D`/`--dump_ui` to log replaced SDL calls. Event lines: `mouse_move X Y`, `mouse_down|up BUTTON X Y`, `key_down|up CODE`, `wait MS`, `quit` (see `code/client/Testing.h`). EOF generates an SDL_QUIT. Example: `printf 'quit\n' | ./build/client/bin/wog_client -l developer -H -E`
- Headless events are scancode-only in practice (no video => key syms may be 0); code reading text input must also accept scancode names where applicable (see `scr_login_handle_event` in `code/client/scr_login.cpp`). Navigation/Return match by scancode. Graphics are stubbed in headless mode; visual verification requires a real display.
- Recording: `-r FILE`/`--record FILE` records events from `SDL_PollEvent` in the same text format (with `wait`). Replay with `wog_client -H -E < FILE`. Works with real or synthetic event input and is independent of `-H`/`-D`.

## Scripts

- `code/tools/create_map.sh` — map/tile generation helper; requires ImageMagick (`identify`, `convert`).
