# Pinned inputs

- rr-decomp: https://github.com/kazuyette/rr-decomp
- Commit: eef47e5212f04c2b3ad0df59ef2647988c417955
- Runtime/build: tools/m0/README.md, tools/m0/build.py
- Original tooling license: upstream MIT LICENSE; game material excluded
- Device workflow: https://github.com/mtoensing/sternenfuchs
- Packaging: https://portmaster.games/packaging.html

## Local changes

- `0001-device-metrics.patch`: optional presentation FPS/frame-time logging and
  an optional profiling hook; does not alter emulated clocks or game timing.
- `0002-register-histogram-cache.patch`: cache diagnostic register-table indices;
  retain all original counters/order, checked against one million accesses.
- Controller map derived from the target's KNULLI `es_input.cfg` and confirmed
  against its SDL joystick GUID, 17 buttons, four axes and one hat.
- No game-derived generated source, binary, disc data or screenshots are tracked.
