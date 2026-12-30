#!/bin/sh
# After build_linux.sh: OUT/ShorterSkirts-<version>.zip, to unpack in the mods folder.   ./pack.sh OUT
set -eu
cd "$(dirname "$0")"
mkdir -p "$1"
v=$(sed -n 's/.*MOD_VERSION "\([0-9.]*\)"$/\1/p' src/version.h)
python3 - "$1/ShorterSkirts-$v.zip" <<'P'
import pathlib, sys, zipfile
root, inner = pathlib.Path("build/pack"), "Shorter Skirts/"
text = {"INSTALL.txt": "INSTALL.txt", "LICENSE": "LICENSE.txt", "NOTICE.md": "NOTICE.txt"}
crlf = lambda b: b.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(root.rglob("*")):
        if f.is_file():
            z.writestr(f.relative_to(root).as_posix(), crlf(f.read_bytes()) if f.suffix == ".ini" else f.read_bytes())
    for a, b in text.items():
        z.writestr(inner + b, crlf(pathlib.Path(a).read_bytes()))
    print(sys.argv[1], *(f"\n  {i.filename} {i.file_size}" for i in z.infolist()))
P
