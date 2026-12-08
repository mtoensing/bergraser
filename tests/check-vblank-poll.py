"""Asset-free recognizer tests. Pass the patched rr-decomp directory."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(sys.argv[1]) / "tools"))
from recomp import translate, vblank_poll_base

base, value = 3, 2
loop = [
    (35 << 26) | (base << 21) | (value << 16),
    0,
    (12 << 26) | (value << 21) | (value << 16) | 1,
    (4 << 26) | (value << 21) | 0xFFFC,
    0,
]
assert vblank_poll_base(loop, 0) == base
assert "hw_skip_vblank_poll(r_v1, 5);" in translate("test", 0x80000000, loop)
for i, bit in enumerate([1, 1, 2, 1, 1]):
    altered = loop.copy()
    altered[i] ^= bit
    assert vblank_poll_base(altered, 0) is None
assert vblank_poll_base(loop[:-1], 0) is None
assert vblank_poll_base(loop + loop, 5) == base
# An additional entry point in the body prevents treating it as one block.
alt = [(4 << 26) | 2, 0] + loop
assert "hw_skip_vblank_poll(" not in translate("test", 0x80000000, alt)
print("VBlank loop recognizer tests passed")
