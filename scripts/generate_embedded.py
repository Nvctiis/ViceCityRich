#!/usr/bin/env python3
"""Generate the C headers containing the embedded resources."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

def write_array(path: Path, name: str, data: bytes) -> None:
    lines = [f"static const unsigned char {name}[] = {{"]
    for i in range(0, len(data), 20):
        lines.append(",".join(str(b) for b in data[i:i + 20]) + ",")
    lines.append("};")
    lines.append(f"static const unsigned long {name.replace('_BYTES', '_LEN')} = {len(data)};")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")

def main() -> None:
    locations = (ROOT / "data" / "locations.tsv").read_bytes() + b"\0"
    plugin = (ROOT / "build" / "RichPresence.asi").read_bytes()
    vicehook = (ROOT / "third_party" / "vicehook" / "ViceHook.dll").read_bytes()
    out = ROOT / "companion-c"
    header = out / "embedded.h"
    write_array(header, "LOCATIONS_BYTES", locations)
    with header.open("a", encoding="utf-8") as stream:
        stream.write("#define LOCATIONS_TXT ((const char *)LOCATIONS_BYTES)\n")
        for i in range(0, len(plugin), 20):
            if i == 0:
                stream.write("static const unsigned char ASI_BYTES[] = {\n")
            stream.write(",".join(str(b) for b in plugin[i:i + 20]) + ",\n")
        stream.write("};\n")
        stream.write(f"static const unsigned long ASI_LEN = {len(plugin)};\n")
    write_array(out / "embedded_vicehook.h", "VICEHOOK_BYTES", vicehook)

if __name__ == "__main__":
    main()
