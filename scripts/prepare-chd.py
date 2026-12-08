#!/usr/bin/env python3
"""Prepare a private CHD for this pinned runtime; never overwrite an input."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("chd", type=Path)
p.add_argument("output", type=Path, help="new private directory, outside tracked files")
a = p.parse_args()
source = a.chd.resolve(strict=True)
out = a.output.resolve()
out.mkdir(parents=True, exist_ok=False)
subprocess.run(["chdman", "extractcd", "-i", str(source), "-o",
                str(out / "original.cue"), "-ob", str(out / "original.bin")], check=True)
cue = (out / "original.cue").read_text()
tracks = []
for number, kind, body in re.findall(r"TRACK (\d+) (\S+)\n(.*?)(?=\s+TRACK|\Z)", cue, re.S):
    indices = {int(n): sum(int(v) * m for v, m in zip(t.split(":"), (4500, 75, 1)))
               for n, t in re.findall(r"INDEX (\d+) ([\d:]+)", body)}
    tracks.append((int(number), kind, indices.get(0, indices[1]), indices[1]))
if len(tracks) != 13 or tracks[0][1] != "MODE2/2352":
    raise SystemExit("Expected SLPS-00001: one MODE2 data track and twelve audio tracks")
raw = out / "original.bin"
if raw.stat().st_size % 2352:
    raise SystemExit("Incomplete raw sectors")
sectors = raw.stat().st_size // 2352
lines = []
with raw.open("rb") as f:
    for i, (n, kind, start, index) in enumerate(tracks):
        end = tracks[i + 1][2] if i + 1 < len(tracks) else sectors
        f.seek(start * 2352)
        data = f.read((end - start) * 2352)
        (out / f"track{n:02}.bin").write_bytes(data)
        if i == 0:
            # MODE2/FORM1: 24-byte header, 2048 bytes of ISO data.
            with (out / "data.iso").open("wb") as iso:
                for offset in range(0, len(data), 2352):
                    sector = data[offset:offset + 2352]
                    if sector[:12] != b"\0" + b"\xff" * 10 + b"\0" or sector[15] != 2:
                        raise SystemExit("Unexpected data-sector format")
                    iso.write(sector[24:2072])
        skip = index - start
        lines += [f'FILE "track{n:02}.bin" BINARY', f"  TRACK {n:02} {kind}"]
        if skip:
            lines.append("    INDEX 00 00:00:00")
        lines.append(f"    INDEX 01 {skip // 4500:02}:{skip // 75 % 60:02}:{skip % 75:02}")
(out / "disc.cue").write_text("\n".join(lines) + "\n")
subprocess.run(["7z", "e", str(out / "data.iso"), "PSX.EXE", f"-o{out}"], check=True)
digest = hashlib.sha1((out / "PSX.EXE").read_bytes()).hexdigest()
if digest != "31ec5d3616a0fdb456da27a984fc5b92259ff1f6":
    raise SystemExit(f"Unsupported PSX.EXE SHA-1: {digest}")
# Delete only this script's intermediate copies, after successful validation.
raw.unlink()
(out / "original.cue").unlink()
print(f"Validated SLPS-00001 ({digest}), 13 tracks; private build inputs: {out}")
