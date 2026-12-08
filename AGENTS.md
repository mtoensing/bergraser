# Bergraser: fastest playable RG40XX-H MVP

## Goal and priorities
Get the Ridge Racer PS1 port/native recompilation running on the real Anbernic
RG40XX-H as quickly as practical. Read `AGENT_TASK.md` before implementation;
and `KNOWN_BLOCKERS.md`; they contain the chosen upstream, private game-input
requirements, deployment paths, earlier findings and detailed acceptance checks. Read relevant `agents_tasks/` or similar
instructions if added later, and preserve existing work.

Deliver in this order:
1. Boot/start through the KNULLI/PortMaster launcher.
2. Reach and use the menu.
3. Use the built-in controller.
4. Play music and sound effects.
5. Drive at least one real track/race.
6. Only then optimize measured gameplay performance and polish packaging.

Reuse the selected existing playable recompilation; do not start a new decomp
or wait for matching decompilation. Prioritize actual build/runtime blockers,
small pragmatic patches and the shortest build/deploy/test loop. Avoid
speculative architecture, broad refactoring and renderer rewrites. An optimized
initial build is appropriate; optimization work must follow hardware evidence.

## Target and real-device testing
- KNULLI/PortMaster, ARM64/aarch64, Allwinner H700.
- 4x Cortex-A53 at approximately 1.5 GHz, 1 GB RAM, 640x480 display.
- Persistent files belong under `/userdata`.
- Test device: `root@RG40XX_HOST:22`, as documented in `AGENT_TASK.md`.
- Launcher: `/userdata/roms/ports/Bergraser.sh`.
- Game directory: `/userdata/roms/ports/bergraser/`.

Follow the Sternenfuchs project's working SSH build/deploy/test approach and
reuse available SSH keys. Verify the actual device architecture and runtime
libraries. As soon as a runnable build is possible, deploy and test on the real
display over SSH; a successful compile or headless run is insufficient. Restore
EmulationStation after a smoke test and preserve all other ports and user data.
Fetch logs, fix the smallest observed blocker and repeat.

Verify startup, menu, controller, audio and a playable race separately. Measure
at least 60 seconds of actual racing, preferably a complete race, including
FPS/frame timing and game time versus wall-clock. Distinguish automated checks
from manual/user-confirmed checks. A slow race is a prototype with a performance
failure, not proof of a completed port. Do not alter physics, timing or visual
correctness to disguise performance problems; 60 FPS is a later enhancement.
If SSH or private inputs are unavailable, record the exact blocker and continue
independent work without claiming a device test ran.

## Repository and scope rules
- No ROMs, disc images, PSX.EXE, copyrighted game assets, extracted data or
  game-derived generated code in git or public CI. Use only the user's existing
  supported game files privately; do not download or distribute game media.
- Do not commit credentials, private keys, private device logs or builds with
  embedded game content. Preserve upstream licenses and notices.
- Follow `AGENT_TASK.md` for the implementation branch `prototype/rg40xx`,
  upstream pinning and minimal launcher/build/deploy/log-fetch scripts.
- No firmware/driver changes, library replacement, overclocking or unrelated
  architecture work. Preserve saves, settings, media and other ports on deploy.
- Use the configured repository-owner GitHub noreply identity for commits;
  do not add AI author/coauthor attribution.

## Progress and findings
Keep this section brief and current after implementation/test milestones: exact
build result, deploy result, furthest verified device behavior, measured race
performance, current blocker and one next action. Put detailed failures/fixes
in `KNOWN_BLOCKERS.md`. Never turn assumptions into
verified results.

- 2026-10-03: Inspected `prototype/rg40xx` at `8138535`. Existing upstream pin,
  launcher and build/deploy/probe/smoke/log-fetch scripts are the starting point;
  extended `AGENTS.md` with MVP priorities and real-hardware acceptance rules.
- Build: full ARM64 game NOT VERIFIED. Earlier asset-free host compile and shell
  syntax checks are recorded in `KNOWN_BLOCKERS.md`; they are not a game build.
- Deploy/device: NOT VERIFIED. Earlier remote-environment SSH failure does not
  establish current local reachability; recheck from the local LAN.
- Performance: NOT TESTED.
- Next: run the existing device probe from the local environment, locate the
  private supported inputs and resolve the first full ARM64 build blocker.
