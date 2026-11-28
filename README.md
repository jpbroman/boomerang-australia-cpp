# Boomerang Australia in C++

Build on Linux or macOS with a C++20 compiler and POSIX sockets. There are no
third-party dependencies.

```sh
./build.sh
```

Start a server with the number of human players and bots. The total must be
between two and four. Start one client per human player in a separate terminal.

```sh
./out/BoomerangAustralia 1 1
./out/BoomerangAustralia 127.0.0.1
```

The server listens on TCP port 2048 when human players are present. Use the C++
client with the C++ server. Its length-prefixed text protocol differs from the
Java application's object-stream protocol.

Select cards by their displayed letter or symbol, and activities by number.
Enter `0` to skip an activity. The server retries invalid choices and replaces
disconnected players with bots. To run a complete game without networking:

```sh
./out/BoomerangAustralia 0 4
```

`deck.hpp` defines the 28 Australia cards. `game.cpp` runs drafting, scoring,
and ranking. `main.cpp` handles the command line and server setup.

## Client UI architecture

The client is split so the UI can be replaced without touching the protocol or
the game engine:

- `socket.hpp` — length-prefixed frame transport.
- `client_session.cpp` — translates `M` / `Q` / `A` / `F` frames into UI calls.
- `client_ui.hpp` — the `ClientUi` interface (`show`, `ask`, `finished`).
- `terminal_ui.cpp` — the current console implementation.

`main.cpp` selects the implementation through `makeClientUi()`. The default is
`BOOMERANG_UI=terminal`. A graphical client can implement `ClientUi` and add one
branch to that factory; `game.cpp` and `socket.hpp` stay unchanged. For a GUI
event loop, run `runClientSession()` on a worker thread and marshal UI calls to
the GUI thread.


## Building and testing (CMake)

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build
```

## Coverage

```sh
cmake -S . -B build -DCOVERAGE=ON
cmake --build build -j
ctest --test-dir build
lcov --capture --directory build --output-file coverage.info
lcov --remove coverage.info '/usr/*' '*/_deps/*' --output-file coverage.info
genhtml coverage.info --output-directory coverage

## Diagrams

`architecture.mmd` shows the module structure, `flowchart.mmd` the control flow,
and `dynamics.mmd` the runtime message flow between CLI, sockets, exchange,
engine, RNG, and log. Rendered PNG versions are in `diagrams/`.
```
