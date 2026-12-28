#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Builds the check of what a press is for (tools/press-check.cpp) into build/test and runs it; it opens no window:
#   bash tools/build-press-check.sh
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
    -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -static -I"$PILL_ROOT/common" \
    "$here/tools/press-check.cpp" -o "$out/press-check.exe" -ld2d1 -ldwrite -lole32 -luuid
"$out/press-check.exe"
