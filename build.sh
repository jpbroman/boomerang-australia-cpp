#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p out
gtk_flags=$(pkg-config --cflags --libs gtk4)
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Wpedantic -O2 main.cpp game.cpp protocol.cpp client_session.cpp terminal_ui.cpp gui_app.cpp gui_prompt.cpp $gtk_flags -o out/BoomerangAustralia
