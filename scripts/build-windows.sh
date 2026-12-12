#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
ZIG="${ZIG:-$HOME/.local/zig/zig}"
mkdir -p build
"$ZIG" c++ -target x86_64-windows-gnu -O2 -s -shared \
  -o build/RichPresence.asi plugin/RichPresence.cpp -lkernel32 -lshell32 -lole32
python3 scripts/generate_embedded.py
companion-c/build-windows.sh
cp companion-c/GTA6RichPresence.exe build/GTA6RichPresence.exe
echo "Binary ready: build/GTA6RichPresence.exe"
