#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p out
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Wpedantic -O2 main.cpp game.cpp -o out/BoomerangAustralia
