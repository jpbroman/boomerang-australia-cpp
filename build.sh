#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p out
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Wpedantic -O2 main.cpp game.cpp client_session.cpp terminal_ui.cpp -o out/BoomerangAustralia
