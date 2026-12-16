# GTA SA Port 1.0.9 — experimental CLEO and limits

Private, experimental build. Version `1.0.9` (versionCode **31**) installs
straight over 1.0.8 and earlier — same signing key, no uninstall.

The APK contains **no game assets**. Each phone still supplies its own PC GTA
San Andreas 1.0 folder.

**Discord for test builds and reports:**
**https://discord.gg/q7F2nTwqey**

---

## What is new

### CLEO `.cs` scripts (experimental)

The port now runs PC CLEO scripts: `.cs`, `.cs3`, `.cs4` and `.csa` files in
`GTA-SA/CLEO/` or anywhere under `GTA-SA/modloader/` start automatically as a
script of their own, the same way Batinato's PS2 recompiled port does it.

- Every script is a private thread; normal game commands (`0000`–`0A8B`) go
  through the game's own command handler, so models, cars, peds, cameras,
  text, markers and missions work as they do in `main.scm`.
- CLEO's extra commands (`0A8C` and up) are implemented by the port: integer
  and float maths, `0A92`/`0A94` custom scripts and missions, `0AB1`/`0AB2`
  calls, shared variables, text boxes and formatted text, typed text, file
  read/write/seek, bit operations, entity searches and small helpers.
- Scripts are budgeted: at most 48 threads, 2,500 commands per script per
  frame, 60,000 commands per frame and 6 ms of CPU per frame.
- A script that uses an unsupported command stops by itself with a `[cleo]`
  line in the log; the game and the other scripts keep running.

**Not supported, and stopped on purpose:** `.asi`, `.dll` and CLEO+ plugins
(they are x86 Windows code), raw PC memory reads/writes (`0A8C`, `0A8D`,
`0AC6`–`0AC9`, `0DD8`/`0DD9`), native code calls (`0AA2`–`0AA8`, `0DDE`),
and commands for script/file pointers. The pointer commands `0A96`–`0A98`
and `0AEA`–`0AEC` consume their operands and return `0` instead of a PC
address; keyboard checks and audio streams answer `false`/`0`. Scripts that
need a PC address cannot work here.

### Modloader on Android

The Android build now initialises the existing modloader. With an empty
`GTA-SA/modloader/` nothing changes; with files in it, data files are merged
and IMG archives are mounted as on the desktop build. This is what lets a CLEO
script come with its own models or data.

### Experimental limit adjuster

A small, safe subset of Fastman92's Limit Adjuster reads
`GTA-SA/limit_adjuster.ini` (or `GTA-SA/modloader/limit_adjuster.ini`):

```ini
; values are optional; these are examples
PedPool = 200          ; default 140, max 240
VehiclePool = 160      ; default 110, max 200
ObjectPool = 500       ; default 350, max 700
StreamingMemory = 96   ; MB; default is the game's own
```

Values may only be raised: the game's save/replay tables and loops are sized
for the defaults, so a smaller value is clamped back up and logged.

The pools are created at these sizes and the arrays indexed by a pool slot are
sized for the maximum, so raising them is safe. IDs that would need new
streaming tables (the full Fastman92 model-ID limits) are **not** raised: a
`ModelIds`/`VehicleIds` key is logged and ignored.

This is inspiration from the PS2 port's limit work, not FLA compatibility: a
Windows `.asi` cannot run on arm64.

### Co-op

The co-op protocol is the same as 1.0.8. Use the same build on both phones.
Everything from 1.0.8 (melee animation, visible driver, locked ghost car,
joining at the host's position, `net <ms> | <m>`) is unchanged.

---

## How to test

1. Install 1.0.9 on both phones (same build).
2. Put one or two simple `.cs` scripts in `GTA-SA/CLEO/`.
3. Start the game and load a save; the log should show
   `[cleo] found N scripts` and `[cleo] started N scripts`.
4. Try the same co-op checks as 1.0.8.

If a script stops immediately, the log names the opcode. Send the script name
and that `[cleo]` line in Discord. Start with small scripts (spawn a car,
print text, teleport); a script that turns the whole game into a total
conversion needs the parts listed as unsupported above.
