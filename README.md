# Boomerang Australia in C++

Build on Linux or macOS with a C++20 compiler and POSIX sockets. The game engine
has no third-party dependencies. The graphical client uses GTK4, so building the
client also needs the GTK4 development headers (for example
`sudo apt install libgtk-4-dev`) and `pkg-config`.

```sh
./build.sh
```

Start a server with the number of human players and bots. The total must be
between two and four. Start one client per human player in a separate terminal.

```sh
./out/BoomerangAustralia 1 1
./out/BoomerangAustralia 127.0.0.1
```

The server listens on TCP port 2048 when human players are present. The client
sends a v1 `H` hello frame and uses the structured UI protocol described in
`../code-gui/protocol/PROTOCOL.md`, so it also works with the Rust and Python
servers. To connect to an older server that only understands the original text
protocol, add `--legacy`:

```sh
./out/BoomerangAustralia --legacy 127.0.0.1
```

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

- `socket.hpp` — length-prefixed frame transport and hostname connection.
- `client_session.cpp` — translates `M` / `Q` / `A` / `F` frames into UI calls.
- `client_ui.hpp` — the `ClientUi` interface (`show`, `ask`, `finished`).
- `terminal_ui.cpp` — the console implementation (default).
- `gui_app.cpp` — the GTK4 implementation.
- `gui_prompt.cpp` — turns text prompts into card and button choices.

`main.cpp` selects the implementation with `BOOMERANG_UI`. The default is
`terminal`; use `gui` for the graphical client:

```sh
BOOMERANG_UI=gui ./out/BoomerangAustralia 127.0.0.1
```

The GTK4 window shows the message log, draws the current cards as labelled
rectangles with Cairo, and creates one button per user action from each prompt.
The cards wrap to as many columns as the current window width allows, and a
card can be clicked directly instead of using its button. An entry field accepts
typed answers as a fallback. `runClientSession()` runs on a worker thread; UI
updates are marshalled to the GTK thread with `g_idle_add`, and `ask()` waits on
a promise until a card, button, or the entry is used. Closing the window cancels
the session, so the server replaces that player with a bot. `game.cpp` and the
wire protocol are unchanged.

## Building and testing (CMake)

```sh
cmake -S . -B build
cmake --build build -j
ctest --test-dir build
```

The tests cover parsing/scoring, the four-bot game, and conversion of protocol
prompts into GUI choices.

## Coverage

```sh
cmake -S . -B build -DCOVERAGE=ON
cmake --build build -j
ctest --test-dir build
lcov --capture --directory build --output-file coverage.info
lcov --remove coverage.info '/usr/*' '*/_deps/*' --output-file coverage.info
genhtml coverage.info --output-directory coverage
```

## Diagrams

`architecture.mmd` shows the module structure, `flowchart.mmd` the control flow,
and `dynamics.mmd` the runtime message flow between CLI, sockets, exchange,
engine, RNG, and log. Rendered PNG versions are in `diagrams/`.
