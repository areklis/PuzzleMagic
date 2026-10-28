"""Packs a packaged Linux build into a tarball for players: the demo, or with --full the full game.

    python Tools/package_linux.py <LinuxDemo folder> <output.tar.gz> [--full]

The demo and the full game are the same build; only the DemoBuild.txt marker differs. The archive holds one folder,
WyrdHands_Demo (or WyrdHands with --full), with:
- the packaged game (debug symbols and the Manifest_*.txt file lists left out, as in the Windows demo zip);
- PuzzleGame5x5/DemoBuild.txt, which makes the game the demo (see PuzzleDemo.h); left out with --full;
- WyrdHands.sh in place of the engine's PuzzleGame5x5.sh: it starts the Shipping game with -NotInstalled, so settings and
  progress stay in the game's folder (the Windows demo's launcher does the same), and passes on any arguments.
A tarball keeps the executable bits, which a zip downloaded through a browser can lose. The bits are set here explicitly, since the
files come from a Windows disk: the launcher and every file in Binaries/Linux without an extension, plus .so libraries.
"""
import io
import os
import sys
import tarfile
import time

args = [a for a in sys.argv[1:] if a != "--full"]
full_game = "--full" in sys.argv[1:]
src, out = args[0], args[1]
top = "WyrdHands" if full_game else "WyrdHands_Demo"

LAUNCHER = """#!/bin/sh
# Wyrd Hands: starts the game, keeping its settings and saves in this folder.
HERE="$(cd "$(dirname "$0")" && pwd)"
GAME="$HERE/PuzzleGame5x5/Binaries/Linux/PuzzleGame5x5-Linux-Shipping"
if [ ! -x "$GAME" ]; then
    echo "Wyrd Hands: $GAME is missing or not executable. Extract the whole archive first (tar -xzf <the .tar.gz file>)." >&2
    exit 1
fi
chmod +x "$GAME" 2>/dev/null
exec "$GAME" PuzzleGame5x5 -NotInstalled "$@"
"""


def executable(rel):
    name = os.path.basename(rel)
    return ("/Binaries/Linux/" in "/" + rel and "." not in name) or name.endswith(".so") or ".so." in name or name.endswith(".sh")


def add_bytes(tar, name, data, mode):
    info = tarfile.TarInfo(name)
    info.size = len(data)
    info.mode = mode
    info.mtime = int(time.time())
    tar.addfile(info, io.BytesIO(data))


if os.path.exists(out):
    os.remove(out)
count = 0
with tarfile.open(out, "w:gz", compresslevel=6, format=tarfile.PAX_FORMAT) as tar:
    for root, _, files in os.walk(src):
        for f in sorted(files):
            full = os.path.join(root, f)
            rel = os.path.relpath(full, src).replace(os.sep, "/")
            if f.endswith((".debug", ".sym", ".pdb")) or f.startswith("Manifest_"):
                continue  # debug symbols and the build's file lists are not for players
            if rel == "PuzzleGame5x5.sh":
                continue  # replaced by WyrdHands.sh
            info = tar.gettarinfo(full, top + "/" + rel)
            info.mode = 0o755 if executable(rel) else 0o644
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            with open(full, "rb") as fh:
                tar.addfile(info, fh)
            count += 1
    add_bytes(tar, top + "/WyrdHands.sh", LAUNCHER.encode(), 0o755)
    count += 1
    if not full_game:
        add_bytes(tar, top + "/PuzzleGame5x5/DemoBuild.txt",
                  b"The game is a demo while this file sits here: Demo 1 and Demo 2, tutorial, Desk theme only.\n", 0o644)
        count += 1

with tarfile.open(out, "r:gz") as tar:
    members = tar.getmembers()
    game = [m for m in members if m.name.endswith("/Binaries/Linux/PuzzleGame5x5-Linux-Shipping")]
    marker = any(m.name.endswith("/DemoBuild.txt") for m in members)
    ok = len(members) == count and game and game[0].mode & 0o111 and marker != full_game
print("%s: %d files, game binary %s, %.0f MB" % ("full game" if full_game else "demo", count, "executable" if game and game[0].mode & 0o111 else "MISSING", os.path.getsize(out) / 1e6))
sys.exit(0 if ok else 1)
