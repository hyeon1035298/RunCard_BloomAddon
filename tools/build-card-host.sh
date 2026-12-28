#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Builds the card test program (tools/card-host.cpp) into build/test and runs it:
#   bash tools/build-card-host.sh [--en] [--look default|glass] [--accent RRGGBB] [--accent-dark RRGGBB] [--solid] [--scale N]
# The picture goes to build/test/cards.png (cards-en.png with --en; -glass before .png with that look).
# PILL_ROOT as in build.sh.
set -euo pipefail

here="$(cd "$(dirname "$0")/.." && pwd)"
if [[ -z "${PILL_ROOT:-}" ]]; then
    for d in "$here/../PillTaskbar_BloomAddon" "$here/../PillTaskbar"; do
        if [[ -f "$d/tools/build-addon.sh" ]]; then PILL_ROOT="$d"; break; fi
    done
fi
cxx="${CXX:-/c/Program Files/Windhawk/Compiler/bin/clang++.exe}"
out="$here/build/test"
mkdir -p "$out"
"$cxx" -target x86_64-w64-mingw32 -std=c++23 -O1 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers \
    -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -municode -static -I"$PILL_ROOT/common" \
    "$here/tools/card-host.cpp" -o "$out/card-host.exe" -ld2d1 -ldwrite -lwindowscodecs -lole32 -luuid
name="cards"
for a in "$@"; do [[ "$a" == "--en" ]] && name="cards-en"; done
for ((i = 1; i < $#; i++)); do
    next=$((i + 1))
    if [[ "${!i}" == "--look" && "${!next}" != "default" ]]; then name="$name-${!next}"; fi
done
"$out/card-host.exe" "$(cygpath -w "$out/$name.png")" "$@"
