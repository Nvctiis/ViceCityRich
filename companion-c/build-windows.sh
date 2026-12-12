#!/usr/bin/env bash
# Standalone Windows build, without a CRT.
# -fno-builtin stops the compiler from replacing some calls with
# mini-runtime functions recursively.
set -euo pipefail
cd "$(dirname "$0")"
ZIG="${ZIG:-$HOME/.local/zig/zig}"
"$ZIG" rc /c 65001 /fo resources.res resources.rc
"$ZIG" cc -target x86_64-windows-gnu -DNOCRT -nostdlib \
  -fno-builtin -O2 -s -o GTA6RichPresence.exe main.c minilib.c resources.res \
  -lkernel32 -luser32 -lshell32 -lwinhttp -Wl,-e,mainCRTStartup -Wl,--subsystem,windows
echo "OK: GTA6RichPresence.exe"
objdump -p GTA6RichPresence.exe | grep -A2 "DLL Name" || true
if objdump -d GTA6RichPresence.exe --no-show-raw-insn | \
   awk '{addr=$1; sub(/:/,"",addr); if ($2=="jmp" && $3=="0x"addr) found=1} END {exit !found}'; then
  echo "Error: infinite loop detected in the binary." >&2
  exit 1
fi
