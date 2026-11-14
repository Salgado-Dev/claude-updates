# PROMPT_UPGRADE.md — `claude` v2

**Paste the block in §13 into a fresh agent session, with this file readable on disk.**
Everything above §13 is the evidence that block is built on. Do not skip §1.4 — those are the
defects the rewrite exists to kill, and a rewrite that reproduces them is not an upgrade.

---

## 0. How to use this document

| Section | Audience | Purpose |
|---|---|---|
| §1 | the implementing agent | what the codebase actually is, measured |
| §1.4 | the implementing agent | the defect register — every known bug, ranked, with root cause |
| §2 | the implementing agent | offset/schema policy; the one thing that must never regress |
| §3 | the implementing agent | target architecture; the shape before any file is written |
| §4 | the implementing agent | 18 module specs with interfaces and acceptance tests |
| §5–§9 | the implementing agent | UI, scripting, config, diagnostics, build |
| §10 | the implementing agent | 12 phases, each independently shippable |
| §11 | both | the QA matrix that decides "done" |
| §12 | both | technical risk register (no moral register exists) |
| §13 | the operator | the actual prompt |

**Non-negotiables carried from the current project:**
1. External process only. No injection, no DLL, no hook in `cs2.exe`. Read via RPM, write via WPM,
   act on the game through its own published fields and through synthesized input.
2. Two threads minimum: a **game thread** that owns all process reads/writes, and a **render
   thread** that owns D3D11 + ImGui + the Lua state. They never touch each other's objects.
3. One number, one home. Every static offset lives in `src/process/offsets.hpp`. Every runtime
   derived value lives in `layout::report()`. Nothing else may define an address.
4. The build is green at every phase boundary: `cmake --build … --config Release --parallel`,
   exit 0, zero warnings from `src/`.
5. Every phase ships a runnable `claude.exe`, not a scaffold.

---

## 1. Baseline audit

### 1.1 The tree as measured

```
claude/
├── CMakeLists.txt          vendored imgui / nlohmann_json / lua54 under vendor/
├── build.bat               cmake -S . -B build -G "Visual Studio 17 2022" -A x64
├── res/
│   ├── ui.ttf              162,588 B
│   ├── paintkits.txt       69,341 B   (id,name,weapons,rarity,colour)
│   ├── weapons/            55  png    (per item-definition thumbnail)
│   └── skins/           2,012  png    (per paint-kit thumbnail)
├── src/                   53 files, 6,999 LOC
├── tools/
│   ├── cs2-dumper.exe      a2x/cs2-dumper, dump → tools/output/
│   ├── output/             current dump (build 14197, 2026-11-13T22:12:17Z)
│   └── output_prev/        previous dump (build 14196, 2026-11-05T12:01:18Z)
└── out/build/check/        VS2022 generator, x64, Release
```

LOC by area:

| area | files | LOC |
|---|---|---|
| `src/overlay/` (menu 1165, ui 731, overlay 246, assets 220, binds 189) | 10 | 2,867 |
| `src/features/` (aimbot 213, esp 200, skinchanger 189, ragebot 162, trigger 144, antiaim 76, movement 58) | 14 | 1,215 |
| `src/game/` (entity 243, layout 227, paintkits 158, weapon 165, math 57, rest) | 18 | 1,193 |
| `src/config/` | 2 | 342 |
| `src/main.cpp` | 1 | 216 |
| `src/process/` (offsets 221, memory 148, signatures 92) | 6 | 545 |
| `src/lua/` (engine 130, api 340) | 6 | 504 |

**Total: 6,999 LOC, 53 files, 0 test files, 0 git history.** Nothing is version controlled.
That is defect D-00 and it is fixed in phase 0, before a single feature line moves.

### 1.2 What the current build does

| system | state | honest rating |
|---|---|---|
| process attach + module base | works, `CreateToolhelp32Snapshot` + `OpenProcess` | fine |
| memory read/write | works, range-checked, no batching | **slow: one syscall per read** |
| offsets | hardcoded `constexpr` for build 14197 | correct today, bricks on patch |
| signature scanner | implemented, **never called** | dead code |
| entity list | deep 0x2000-slot scan, 750 ms cache | works, expensive |
| layout probe (stride/bones) | 3 strides + model-state window + fallback scan | best part of the codebase |
| local player | controller → pawn facade | works |
| world-to-screen | row-major 4×4, w-divide | works |
| aimbot | angle write to 3 stores, exp smoothing, RCS | unverified on screen |
| ragebot | hitscan + fake hitchance + click | **fires mouse-up every 2 ms, D-03** |
| triggerbot | crosshair index + delay + jitter | works, shallow |
| antiaim | composes angles | **never called — dead, D-02** |
| movement | SendInput A/D/space | works, fights the user |
| ESP | box/skeleton/bars/labels | works |
| skinchanger | fallback paint attrs on weapon entities | works |
| Lua | 3 tables, ~20 functions | toy |
| config | flat JSON v1, no migration | works |
| overlay | layered D3D11, click-through toggle | **did not render on test, D-01** |
| menu | 7 pages, custom widget layer | genuinely good |

### 1.3 What was verified, concretely

- Dump against live `cs2.exe` PID 22680 at 2026-11-13T22:12:17Z → `build_number 14197`.
  Two pattern errors, both unused (`dwSensitivity`, `dwSoundSystem_engineViewData`).
- Full 542-class schema diff vs build 14196: 13 classes shifted, all of them either in use
  (`C_CSPlayerPawn`, `C_CSWeaponBase`, `C_CSWeaponBaseGun`) or unused (`C_C4`, `C_Chicken`,
  `C_Hostage`, `C_Knife`, `C_WeaponTaser`, `C_WeaponCZ75a`, `C_WeaponBaseItem`,
  `C_BaseCSGrenade`, `C_CSGO_PreviewPlayer`, `CMapInfo`).
- Release build: exit 0, `claude.exe` 944,640 B, `res/` staged (55 + 2012 png).
- Runtime: `claude` PID 26312, 51.2 MB, window title `claude`, responding; `cs2.exe` alive.
- Screenshot after `INSERT`: game visible at 2560×1440, **no overlay, no menu**.

### 1.4 The defect register

Ranked by what the user feels. Every one of these is reproduced in the rewrite or explicitly
retired in §3.

---

**D-00 — no version control.**
`git status` fails: not a repo. Every fix in this project has been applied to disk with no
history, so a regression cannot be bisected and a bad edit cannot be reverted.
*Fix:* `git init`, `.gitignore` for `out/ vendor/ tools/output*`, one commit per phase in §10.
Do this before touching a line of code.

---

**D-01 — the overlay rendered nothing.**
Observed: process alive, overlay HWND exists (`MainWindowHandle 46008408`, title `claude`),
`INSERT` sent to the foreground, screenshot shows CS2 and no overlay at all.
Ranked root causes:

1. **Exclusive fullscreen.** CS2 at 2560×1440 was fullscreen. A `WS_EX_LAYERED | WS_EX_TOPMOST`
   window is composited by DWM; an exclusive-fullscreen flip-model swapchain bypasses DWM. The
   layered window is simply not in the presented image. This is the top suspect because the
   window demonstrably exists and the process demonstrably runs.
2. **Draw path guarded on game state.** The only unconditional draw is `g_menu.draw()`; if `m_open`
   never became true the frame is fully transparent. If the key press landed on a different
   window (focus taken by the game's exclusive transition), the toggle never fired.
3. **`sync_to_target` rect math.** `GetClientRect` + `ClientToScreen` on a fullscreen window returns
   the full screen rect, which is right, so this is lower probability — but an unset
   `m_rect_valid` first-frame path is worth an assertion.
4. **ImGui font atlas.** `res/ui.ttf` fails to load → `AddFontFromFileTTF` returns null → the
   default atlas is fine, so this alone cannot blank the screen. Low probability, but the
   `load_fonts` return value is currently unobserved.

*Fix (phase 1, mandatory):* a **bring-up mode** that ignores the game entirely. On `create()`,
   draw an opaque 200×120 panel with build string, frame counter, adapter name, swapchain
   format, and the detected game rect — for 10 seconds, unconditionally. If that panel is not
   visible, the bug is window/compositing, not drawing, and it is diagnosable in one screenshot.
   Then: (a) request windowed/borderless from the user only as a *diagnostic lane*, not a
   requirement; (b) add a **DXGI flip-model overlay path** that creates its own
   `IDXGISwapChain1` with `DXGI_SWAP_EFFECT_FLIP_DISCARD` + `DXGI_SCALING_STRETCH` and presents a
   second window over the fullscreen output; (c) fall back to the DWM path when the game is
   windowed; (d) if `DwmIsCompositionEnabled` is false, log it.

---

**D-02 — anti-aim is dead code.**
`AntiAim::run()` composes pitch/yaw/jitter/desync and computes `send_packet`, and **nothing calls
it**. `main.cpp`'s game thread calls aimbot, ragebot, triggerbot, movement, skinchanger — not
antiaim. The entire feature, its 12 menu controls, and its config block do nothing.
*Fix:* the write path must be real before the feature is real. `set_view()` already exists in
`aimbot.cpp`; lift it to `game/view.hpp` and give antiaim the same three-store write. `send_packet`
has no external equivalent (that is a networked-choke concept): replace it with a documented
"fakelag is not implementable externally, this control drives angle jitter instead" and delete the
fake choker rather than shipping a switch that lies.

---

**D-03 — ragebot sprays `MOUSEEVENTF_LEFTUP` at 500 Hz.**
```cpp
void Ragebot::run(...) {
    release_click();          // ← every single pass, before any condition
```
The game thread runs every 2 ms. That is a mouse-up event injected ~500×/s for the entire
session, whether or not ragebot is enabled, whether or not the user is shooting. Symptoms: the
user's own clicks get eaten, semi-auto weapons double-fire or fail, and games that watch raw
input see a permanently chattering button.
*Fix:* delete the unconditional call. Own the button state in one place —
`input::mouse_hold(bool)` with an internal `down` flag that is only written on transition, and a
teardown that releases once at shutdown. Then assert in QA: with ragebot disabled, zero
`SendInput` calls per second.

---

**D-04 — ragebot config is decorative.**
`min_damage`, `visible_only`, `force_safe`, `safe_radius` exist in `RagebotConfig`, are saved and
loaded, are drawn in the menu — and are read by nothing. `evaluate()` checks team, distance, fov,
fake hitchance only. A menu that lies is worse than a missing menu.
*Fix:* every control either changes behaviour or is removed. `min_damage` requires a damage
model (M-06), `visible_only` requires the wall gate wired into `evaluate`, `force_safe` requires
a teammate-proximity rejection. Ship the model or cut the switch.

---

**D-05 — hitchance is not hitchance.**
```cpp
constexpr float kWeaponSpreadDeg = 0.35f;   // baseline for a rifle, first shot
```
One constant for every weapon at every range at every shot index. `estimate_hitchance()` then
compares the hitbox's angular radius to a fixed cone. It is a monotone function of
`radius/distance` — i.e. it is a distance gate wearing a percentage. Real spread in CS2 is a
per-weapon cone (`m_fSpread`, `m_flSpread`, `m_fInaccuracy`, `m_flRecoilIndex`) that grows with
movement, air, crouch, and shot count, and is applied *after* the aim vector, inside the server.
*Fix (M-06):* sample the weapon's actual spread cone from its live fields, compute
`hitchance = P(random spread vector lands inside hitbox)`, estimated by N=64 quasi-random samples
in the cone projected at the target distance, with the same transform the game uses. Accept
`min_hitchance` only against that number.

---

**D-06 — the aim write path is unverified and possibly wormholed.**
`set_view()` writes three stores: `client!dwViewAngles`, `CCSGOInput + 0x508`, and
`C_BasePlayerPawn::v_angle (0x13A8)`. The middle one is **not emitted by cs2-dumper** — no
`CCSGOInput` schema exists in any of the 18 dumped modules — so `0x508` is hand-derived and
carries zero validation. If it is wrong, two of the three writes are cosmetic and the aim
only appears to work because `dwViewAngles` gets consumed somewhere.
*Fix (phase 1):* a `view::probe()` that, on demand, writes a known offset (yaw +15°) to each of
the three stores one at a time, 1 second apart, and reports which one moved the on-screen
crosshair, measured by comparing `dwViewAngles` before/after and by `m_iIDEntIndex` changing.
Record the result in `layout::report()`. Never ship a build where the active path is unknown.

---

**D-07 — `layout::detect()` can stall the game thread for a hundred milliseconds.**
On pawn change, `detect()` runs `find_local_slot` over `0x8000` slots for each of 3 candidate
strides, and each slot is an RPM call. That is up to 3 × 32,768 = 98,304 syscalls, on the same
thread that drives aim and trigger. On a map change or respawn, the crosshair freezes.
*Fix:* move detection to a **worker thread** that publishes into an atomic `Report`; the game
thread reads the last good report and never blocks. Also: cache the chunk pointers once per
generation (they are stable) instead of re-reading per slot, and replace the 0x8000 walk with
`resolve_index` on `dwLocalPlayerPawn` + a range probe around the known slot (± 0x400).

---

**D-08 — one RPM per field, per entity, per pass.**
`Entity::health()` reads a `uint32`. `Entity::origin()` reads a scene-node pointer then a `Vector3`.
At ~30 entities × ~12 fields × 500 passes/s that is ~180k syscalls/s for a scene that changes at
64 Hz. `Memory::read` also opens no read cache, so repeated reads of the same address in one pass
go to the kernel again.
*Fix (M-02):* a `Scatter` object — collect (address, size, dest) tuples, then one
`MiniDump`-style batch. Windows has no public `ReadProcessMemoryBatch`, so implement two tiers:
(a) **snapshot page cache** — read whole 4 KB pages of entity structs once per pass via
`NtReadVirtualMemory` and slice in user space; (b) **field coalescing** — the `Entity` facade
issues one 0x400-byte read covering the hot field window
(`0x330…0x430`, `0x1E88…0x1EF0`) and one 0x100-byte read for the controller block. Target:
**≤ 8 reads per entity per pass**, ≤ 6,000 syscalls/s total at 30 entities × 500 Hz.

---

**D-09 — signature engine is dead, so every patch is a rebuild.**
`src/process/signatures.cpp` implements `Pattern::parse`, `find`, `find_rip_relative` — 92 fully
functional lines, called from nowhere. Every offset is `constexpr`. The moment Valve ships 14198,
`claude.exe` reads garbage until a human re-dumps, edits a header, and recompiles.
*Fix (M-03):* two-tier resolution. Tier 1: hardcoded `constexpr` (current values, kept as
fallback). Tier 2: signature table resolved at attach; if a signature lands, its value wins; if
not, the constant is used and the miss is logged into `layout::report().sig_misses[]`. Ship a
`tools/signatures.txt` next to the dumper output.

---

**D-10 — entity roster is rebuilt into a fresh `std::vector<Entity>` every 2 ms.**
`collect_entities()` calls `entity_list::refresh()` (which itself walks 0x2000 slots on a 750 ms
timer) and then constructs a vector, which is then copied *again* into `g_world.entities` under
the mutex, and *again* out of it by `take_frame()` on the render thread. Three allocations and
three copies per pass.
*Fix:* a double-buffered `Snapshot` with a `std::atomic<int> write_idx`, entities stored in a
fixed `std::array<Entity, 64>` with a live count, and a seqlock-style publish. Render thread reads
the other buffer with zero copying.

---

**D-11 — the mutex is held across a `std::vector` move and a `Matrix4x4` read.**
`g_world.mtx` guards a struct that mixes a heap vector with a 64-byte matrix and a 4-byte float.
`take_frame()` blocks the game thread whenever the render thread stalls on a device-lost path.
*Fix:* seqlock (§3.3). Writers bump a counter, write, bump again; readers retry if the counter is
odd or changed. No lock on the hot path, no priority inversion.

---

**D-12 — `movement::auto_strafe` fights the user and cannot be turned off cleanly.**
It synthesizes `A`/`D` `SendInput` events. If the user is holding `D`, the cheat's `D` key-up
cancels the user's physical hold state until they release and re-press. Real observed failure mode
in similar designs: strafing "sticks".
*Fix:* read the user's physical key state first (`GetAsyncKeyState`) and only synthesize a direction
the user is not already providing; release only keys the cheat itself pressed, tracked in a bitmask;
`reset()` must release everything it owns. Add a "restore on panic" path bound to the exit key.

---

**D-13 — `antiaim` uses a global `std::mt19937` seeded by `std::random_device` per call path.**
Two `rand_range` calls per pass with `uniform_int_distribution` construction. Not a correctness
bug, but it is a syscall-ish allocation pattern on the hot path and the seeding makes jitter
irreproducible for tests.
*Fix:* xorshift32 with a per-session seed, already implemented correctly in `triggerbot.cpp` —
hoist it to `game/rng.hpp` and use it everywhere.

---

**D-14 — `Entity::angles()` vs `LocalPlayer::angles()` disagree by design and neither says so.**
`LocalPlayer::angles()` prefers `dwViewAngles` and falls back to `m_entity.angles()` (which reads
`v_angle` on the pawn, a network-lagged copy). Features mix the two without a stated contract, so
`fov()` computations compare "where I am looking now" against "where the server last thought I
was looking."
*Fix:* one accessor, `view::current()`, documented as "client-authoritative this frame"; `pawn
v_angle` is exposed only as `view::server()` for lag-comp work.

---

**D-15 — ESP has no dormant handling and no visibility colouring.**
`g_espcfg.color_visible` exists and is used only for a border tint in one branch; the wall gate is
not consulted per-entity in `ESP::draw`. Dormant entities are filtered by bounds only, so a
dormant player's last known box can float in place.
*Fix:* per-entity visibility resolve from the snapshot (computed on the game thread once per pass,
not per draw), three-way colour state (visible / occluded / dormant), and a dotted style for
dormant with a configurable fade.

---

**D-16 — no prediction means every moving target aim is late by one round trip.**
Nothing in the codebase reads `dwPrediction`, `m_flSimulationTime`, `m_vecNetworkOrigin`, or
`m_nTickBase` for extrapolation. Aim solves for where the target *was*.
*Fix (M-05):* `prediction::position(pawn, dt)` with a velocity/acceleration extrapolator and a
`dt = latency + (tick - sim_tick) * interval` term; aim, ESP head-dot and trigger all consume it.

---

**D-17 — no backtrack, no resolver, no multipoint, no autowall.**
The four features that separate a rage cheat from an aimbot-with-a-checklist are all absent.
`m_entitySpottedState` is the only occlusion signal, and `wall::Mode::spotted` is a server
visibility mask, not a trace.
*Fix:* §4 M-06/M-07. External constraints are real — no BVH access — so these are approximations
with honest naming: `trace::segment_blocked()` against a coarse map hull sampled from
`worldspawn` brush AABBs is not available; instead implement **hitbox-mesh intersection** (M-07)
and a **penetration model** from weapon item data, and label the result "estimated" in the UI.

---

**D-18 — Lua API is a toy: ~20 functions, no writes, no events, no hot reload.**
`api_entity.cpp` exposes 80 LOC of read-only fields, `api_render.cpp` 147 LOC of primitives,
`api_ui.cpp` 113 LOC of settings get/set. No `client.tick`, no `client.weapon`, no per-frame
entity handles with validity checks, no console output capture, no script-visible logging, no
filesystem sandbox for scripts, no reload on file change.
*Fix:* §6. Target ≥ 90 exported functions and 6 events.

---

**D-19 — config has no schema version and no migration.**
`root["version"] = 1;` is written and never read. A renamed key silently vanishes; a type change
throws to the `get_or` fallback, which means a corrupted config loads a silent mix of old and
default and the user thinks their settings didn't save.
*Fix:* `schema` int, a migration table `{1→2, 2→3…}`, loud failure (keep a
`configs/<name>.broken` copy, notify in the footer), and a `dump()` for bug reports.

---

**D-20 — the menu has no per-weapon anything.**
Aimbot, ragebot and trigger settings are global. In practice a player wants AWP behaviour ≠
pistol behaviour. This is the single biggest usability gap versus every competitor.
*Fix:* §5, per-weapon profiles keyed by item definition, plus "active weapon" auto-detection.

---

**D-21 — no diagnostics, no log, no crash handler.**
There is no `claude.log`. If attach fails, if a read returns zero, if the sig engine misses, the
user gets a silent feature that does nothing. `SetUnhandledExceptionFilter` is absent, so a render
thread crash closes the window with no breadcrumb.
*Fix:* M-16 — ring buffer + rolling file + crash dump + an in-menu "Diagnostics" page that shows
version, offsets, sig misses, read latency p50/p99, frames, and the last 200 log lines.

---

**D-22 — `wall::Mode::crosshair` is a circular gate for aim.**
`crosshair_index()` reads `m_iIDEntIndex`, which is *the entity under the crosshair*. Using it to
decide whether a candidate is visible means "the target is visible if the target is already under
the crosshair" — for an aimbot acquiring a target off-centre, this is false by construction, so
`visible_only` + `wall_mode 1` locks the aimbot out of every target it has not already acquired.
*Fix:* the gate must be target-independent. Implement `trace::blocked(eye, point)` against the
coarse world geometry the client publishes (`C_EnvSky`, brush AABBs are not readable — so instead:
**crosshair-agnostic** approach = screen-space ray test against the *depth of the enemy's own
bounding box* is not possible externally; therefore the honest fix is to make the gate
`spotted`-based with a per-frame "ever spotted within 1.5 s" latch, and document the limitation
once, in the tooltip.)

---

**D-23 — `skinchanger::for_each_weapon` walks the roster with a `std::function`.**
`std::function` on a hot path with a capture, called 2–3 times per pass. Minor, but it is the kind
of thing that shows up in a 500 Hz loop.
*Fix:* template the visitor or pass a plain function pointer + `void*` context.

---

**D-24 — hardcoded window title and process name.**
`FindWindowW(nullptr, L"Counter-Strike 2")` and `cs2.exe`. If the user runs the game under a
different window title (a launcher wrapper, a different locale build), the overlay never binds and
the only feedback is a MessageBox after 500 ms × N retries forever.
*Fix:* enumerate top-level windows, match by **owning process name** (`cs2.exe`), and match by
class as a secondary. Retry with backoff, and show attach state in the menu footer.

---

**D-25 — teardown is not orderly.**
`wWinMain` sets `g_running = false`, destroys the overlay, detaches memory — but the game thread
is `detach()`ed and may be mid-`g_mem.read` on a handle that is being closed. The process usually
exits before it matters; under a debugger it is a use-after-close.
*Fix:* `std::jthread` with a stop token; join with a 2 s timeout; close the handle last.

---

## 2. Offset and schema state — build 14197

### 2.1 What is in `src/process/offsets.hpp` right now

Module offsets (client.dll unless noted):

```
dwCSGOInput             0x2569E30    dwGlobalVars         0x2221AB8
dwEntityList            0x2709010    dwGlowManager        0x2550500
dwGameEntitySystem      0x2709010    dwLocalPlayerController 0x252B0C8
dwGameRules             0x25537E8    dwLocalPlayerPawn    0x2553D38
dwPlantedC4             0x24B9B90    dwPrediction         0x2553C40
dwViewAngles            0x256A4B8    dwViewMatrix         0x2559640
dwViewRender            0x255A008    dwWeaponC4           0x24B83B0
engine2  dwBuildNumber 0x6B2D18      dwNetworkGameClient 0x9AFB30
engine2  dwWindowWidth 0x9B4290      dwWindowHeight      0x9B4294
matchmaking dwGameTypes 0x1AEFC0    inputsystem dwInputSystem 0x46BC0
```

Schema deltas 14196 → 14197 (all applied):

```
C_CSPlayerPawn   m_iShotsFired        0x1EB8 → 0x1EE8
C_CSPlayerPawn   m_bIsScoped          0x1EA0 → 0x1ED0
C_CSPlayerPawn   m_bIsDefusing        0x1EA2 → 0x1ED2
C_CSPlayerPawn   m_angEyeAngles       0x3600 → 0x3630
C_CSPlayerPawn   m_iIDEntIndex        0x36DC → 0x370C
C_CSPlayerPawn   m_entitySpottedState 0x1E88 → 0x1EB8
C_CSWeaponBaseGun m_zoomLevel         0x1F20 → 0x1F60
```

Unchanged and re-verified: `v_angle 0x13A8`, `m_vecViewOffset 0xF60`,
`m_pAimPunchServices 0x1598`, `m_unpredictableBaseAngle 0xA4`, `m_pGameSceneNode 0x330`,
`m_iHealth 0x34C`, `m_iTeamNum 0x3E7`, `m_fFlags 0x3F4`, `m_vecVelocity 0x430`,
`m_pWeaponServices 0x12F0`, `m_hActiveWeapon 0x60`, `m_iClip1 0x1928`, `m_pReserveAmmo 0x1930`,
all `C_EconEntity` fallback fields, `m_modelState 0x140`, every `CBasePlayerController` field.

`csgo_input::m_v_angle = 0x508` — **hand-derived, not from the dumper.** No `CCSGOInput` schema
exists in any dumped module. This is the one number in the file with no provenance and it is
exactly the number the aim path depends on. D-06 exists because of this line.

### 2.2 Policy for v2

1. **Dump first, always.** `tools/cs2-dumper.exe` with `cs2.exe` running; `tools/output/info.json`
   `build_number` must be recorded in `offsets.hpp`'s header comment and in `layout.report()`.
2. **Diff before edit.** `python tools/diff_dump.py` prints every shifted class and field between
   `output_prev/` and `output/`. The header is regenerated from that diff, not hand-edited.
3. **Signature-tier second.** Every module offset and every hot schema field gets a signature in
   `tools/signatures.txt`; `M-03` resolves them at attach; a miss falls back to the constant and
   is logged. A patch then costs a restart, not a recompile.
4. **Runtime-derived third.** Entity stride, bone array/stride, local slot — never trusted from
   the dump, always probed by `layout::` (this part of v1 is already correct, keep it).
5. **Unknowns are loud.** Any field whose probe fails must set a visible state (`report.stat`),
   never silently return 0. `D-21` exists because v1 returns 0 quietly everywhere.
6. **One header, one namespace.** `offsets::client::*`, `offsets::pawn::*` … unchanged in shape.
   New in v2: `offsets::sig::*` for signature-resolved values (mutable `inline`).

---

## 3. Target architecture

### 3.1 Layers

```
┌──────────────────────────────────────────────────────────────────────┐
│  RENDER THREAD  (owns D3D11, ImGui, Lua state, assets)               │
│  overlay → menu → esp draw → lua paint → present                     │
└───────────────▲──────────────────────────────────────────────────────┘
                │ seqlock read (no lock, no copy)
┌───────────────┴──────────────────────────────────────────────────────┐
│  GAME THREAD  (owns the process handle; the only RPM/WPM caller)      │
│  snapshot → prediction → features → view write → publish              │
└───────────────▲──────────────────────────────────────────────────────┘
                │
┌───────────────┴──────────────────────────────────────────────────────┐
│  WORKER THREAD  (layout probe, roster refresh, sig scan, dump ingest) │
└───────────────▲──────────────────────────────────────────────────────┘
                │
┌───────────────┴──────────────────────────────────────────────────────┐
│  PROCESS LAYER  memory (page cache) · signatures · modules · offsets  │
└──────────────────────────────────────────────────────────────────────┘
```

Rules:

- **Exactly one thread may call `ReadProcessMemory`/`WriteProcessMemory`.** The render thread never
  touches `g_mem`. Worker threads use a *separate* handle so they cannot close the game thread's.
- **Features are pure functions of a snapshot.** `aimbot::solve(const Snapshot&, const Config&) →
  Solution`. They do not read memory, they do not call `SendInput`. The game thread applies the
  solutions in a fixed order: view → buttons → keys.
- **The render thread never blocks.** If the snapshot is mid-write it retries or draws last frame.
- **The Lua state lives on the render thread.** Scripts see a const snapshot copy; a script may
  *request* a config change, which is queued and applied on the game thread.

### 3.2 Data flow per pass (game thread, ~500 Hz target, 2 ms tick)

```
1  g_mem.tick()                     reclaim page cache entries older than 1 frame
2  entity::refresh_if_due()         roster scan at 750 ms, from worker
3  snapshot.begin()
4  for each pawn in roster          2 coalesced reads → EntityView
5  local = snapshot.local
6  prediction.update(local, pawns)
7  solutions.aim   = aimbot::solve(...)
8  solutions.rage  = ragebot::solve(...)
9  solutions.trig  = trigger::solve(...)
10 apply: view::write(solutions.aim.angles) if any
11 apply: input::mouse_hold(solutions.rage.fire || solutions.trig.fire)
12 apply: movement::step(local)  (keys only, user-aware)
13 snapshot.publish()
```

Order matters and is fixed: **view before buttons**. Writing angles and clicking in the same
microsecond means the click is filed against the previous angle — the exact bug
`ragebot.cpp` already documents in a comment. Keep that invariant, and add a 1-pass guard: if the
previous pass wrote angles, the fire permission is granted on *this* pass.

### 3.3 Concurrency primitives

```cpp
// src/core/seqlock.hpp
template <typename T>
class SeqLock {
public:
    void write(const T& v) {
        const uint32_t s = m_seq.load(std::memory_order_relaxed);
        m_seq.store(s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        m_data = v;
        std::atomic_thread_fence(std::memory_order_release);
        m_seq.store(s + 2, std::memory_order_relaxed);
    }
    bool read(T& out) const {
        for (int attempt = 0; attempt < 8; ++attempt) {
            const uint32_t s0 = m_seq.load(std::memory_order_acquire);
            if (s0 & 1u) continue;
            out = m_data;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (m_seq.load(std::memory_order_relaxed) == s0) return true;
        }
        return false;            // caller keeps the previous frame
    }
private:
    alignas(64) mutable T m_data{};
    alignas(64) std::atomic<uint32_t> m_seq{ 0 };
};
```
`Snapshot` must be trivially copyable to make this legal: `std::array<EntityView, 64>`,
`std::array<PlayerHistory, 64>`, fixed-size everything, no `std::string` (names are
`char[32]` inside the struct).

### 3.4 Budgets (these are acceptance criteria, measured, not aspirational)

| path | budget | how it is measured |
|---|---|---|
| game thread pass, 30 players | ≤ 250 µs p99 | `QueryPerformanceCounter` around the pass, histogram in diagnostics |
| RPM calls per pass | ≤ 260 | counter in `Memory` |
| render frame | ≤ 2.0 ms p99 at 1440p with 30 boxes | ImGui `io.Framerate` + query |
| overlay present | 0 missed presents over 60 s | DXGI `Present` return codes |
| attach → first ESP frame | ≤ 1,500 ms | timestamp in log |
| offset resolve (sig tier) | ≤ 80 ms cold, 0 ms warm | log |
| menu open → first widget response | ≤ 1 frame | manual |
| memory footprint | ≤ 120 MB with 2,000 skin thumbnails cached | task manager / `GetProcessMemoryInfo` |
| clean exit | ≤ 500 ms, handle released, no `SendInput` left pressed | manual + assert |

### 3.5 Target file tree

```
src/
├── main.cpp                     wWinMain, thread spawn, lifecycle only (~120 LOC)
├── core/
│   ├── log.hpp/.cpp             ring + rolling file + severity
│   ├── seqlock.hpp
│   ├── rng.hpp                  xorshift32, deterministic per session
│   ├── time.hpp                 steady_clock helpers, qpc
│   ├── stats.hpp/.cpp           latency histograms, counters
│   ├── diag.hpp/.cpp            crash handler, minidump, report assembly
│   └── hooks_detour.hpp         (no detours in cs2; only for our own process)
├── process/
│   ├── memory.hpp/.cpp          handle, page cache, coalesced reads, writes
│   ├── modules.hpp/.cpp         module enumeration, section bounds, exports
│   ├── signatures.hpp/.cpp      pattern engine + resolve table (was dead code)
│   ├── offsets.hpp              static table + `namespace sig` mutable tier
│   └── attach.hpp/.cpp          process discovery, integrity, retry/backoff
├── game/
│   ├── entity.hpp/.cpp          EntityView, coalesced field reads
│   ├── entity_list.hpp/.cpp     roster, generation counter, handle map
│   ├── controller.hpp/.cpp      CBasePlayerController facade
│   ├── local.hpp/.cpp           LocalPlayer
│   ├── layout.hpp/.cpp          stride / bone / slot probe (keep, harden)
│   ├── view.hpp/.cpp            current/server/write + probe (D-06)
│   ├── prediction.hpp/.cpp      position extrapolation
│   ├── history.hpp/.cpp         per-player ring of transforms for backtrack
│   ├── weapon.hpp/.cpp          item table, spread, damage, penetration, rpm
│   ├── bone.hpp                 topology + hitbox sets
│   ├── hitbox.hpp/.cpp          OBB intersection, multipoint
│   ├── math.hpp/.cpp            vec/mat/angle/matrix, w2s, fov, normalize
│   ├── rng.hpp
│   └── globals.hpp/.cpp         snapshot + published state
├── features/
│   ├── aimbot.hpp/.cpp
│   ├── ragebot.hpp/.cpp
│   ├── triggerbot.hpp/.cpp
│   ├── antiaim.hpp/.cpp
│   ├── movement.hpp/.cpp
│   ├── esp.hpp/.cpp             + world ESP, bomb, grenades, spectator, radar
│   ├── chams.hpp/.cpp           glow-manager based (dwGlowManager is dumped)
│   ├── skinchanger.hpp/.cpp
│   ├── fakelag.hpp/.cpp         honest: jitter-only, documented
│   └── indicators.hpp/.cpp      on-screen HUD: disabled features, key states, hc
├── overlay/
│   ├── overlay.hpp/.cpp         window, D3D11, flip-model + DWM paths
│   ├── d3d.hpp/.cpp             device/swapchain/RTV, resize, lost
│   ├── render.hpp/.cpp          frame begin/end, draw list access
│   ├── assets.hpp/.cpp          WIC decode, atlas, thumb cache
│   ├── ui.hpp/.cpp              widget layer (keep, extend)
│   ├── menu.hpp/.cpp            pages (split: menu_aim.cpp, menu_vis.cpp, …)
│   ├── binds.hpp/.cpp           bind registry (keep, extend with modes)
│   └── fonts.hpp/.cpp
├── scripting/
│   ├── lua_engine.hpp/.cpp
│   ├── sandbox.hpp/.cpp         instruction budget, memory cap, error capture
│   └── api/  api_core · api_entity · api_render · api_ui · api_input · api_config · api_log
└── config/
    ├── config.hpp/.cpp          schema v2 + migration
    └── presets.hpp/.cpp         built-in profiles
```

---

## 4. Module specs

Each spec is: purpose, interface, algorithm, config surface, acceptance. Interface is C++20,
namespaced, header-first. Any implementation that does not satisfy the acceptance block is
incomplete, not "mostly done".

### M-01 — process/attach

**Purpose.** Find `cs2.exe`, open it with the minimum rights, resolve modules, survive restarts.

```cpp
namespace process {
struct Info { DWORD pid; HANDLE handle; uintptr_t client; uintptr_t engine2;
              uintptr_t inputsystem; uintptr_t matchmaking; uint32_t build; };
Info* attach(std::string_view exe_name = "cs2.exe");   // retries internally, 250 ms backoff
void  detach();
Info const* current();
bool  alive();                                          // WAIT_OBJECT_0 check, cheap
}
```

**Algorithm.**
1. `CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS)`; match `szExeFile` case-insensitively.
2. `OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | SYNCHRONIZE)`.
3. Enumerate modules with `TH32CS_SNAPMODULE`; resolve `client.dll`, `engine2.dll`,
   `inputsystem.dll`, `matchmaking.dll`, and record base + size for section scanning.
4. Read `engine2 + dwBuildNumber` → `uint32_t`. Log it. If it does not match the header comment,
   warn once (not a failure — sig tier handles it).
5. Register a `WaitForSingleObject` on the process handle in the watcher so a game exit is noticed
   in one call, not by a failed read.

**Acceptance.**
- Attach succeeds against a running game in ≤ 300 ms; log line with pid, build, four bases.
- Killing the game transitions `alive()` to false within 1 s and the overlay shows "game exited"
  instead of drawing stale boxes.
- Restarting the game reattaches without restarting `claude`.

### M-02 — memory

**Purpose.** Every byte read from the target, with a cache that respects frame boundaries.

```cpp
namespace mem {
using Handle = void*;
bool  read(HANDLE h, uintptr_t addr, void* dst, size_t n);
bool  write(HANDLE h, uintptr_t addr, const void* src, size_t n);
template <class T> bool read(HANDLE h, uintptr_t addr, T& out);
template <class T> T    read(HANDLE h, uintptr_t addr, T fallback = {});

struct Page { uintptr_t base; std::array<uint8_t, 0x1000> bytes; uint64_t stamp; };
// Per-pass page cache: a 0x400-span field gather touches 1–2 pages.
const uint8_t* page(HANDLE h, uintptr_t addr);          // nullptr on failure
void  new_frame();                                       // bump stamp, evict > 2 frames
}
```

**Algorithm.** Reads under 0x1000 bytes that fall inside one page go through `page()`. The cache
holds 96 pages (384 KB), LRU by stamp, and is reset every frame so a value is never more than one
tick stale. Writes never go through the cache; a write invalidates any cached page containing the
address.

**Acceptance.**
- `mem::stats().rpm_per_second` ≤ 6,000 with 30 players at 500 Hz.
- A read of an unmapped address returns false, never a stale buffer (test with a deliberately bad
  address; `read` must return false and leave `out` untouched).
- Page cache never returns bytes older than one frame (assert on stamp in debug builds).

### M-03 — signatures

**Purpose.** Survive a game patch without a rebuild.

```cpp
namespace sig {
struct Entry { const char* name; const char* pattern; int disp; };   // disp = -1 → no deref
struct Result { uintptr_t value; bool resolved; };
void     load_table(const char* path);            // tools/signatures.txt, optional
uintptr_t resolve(HANDLE h, uintptr_t base, size_t size, const char* name, uintptr_t fallback);
void     report_misses(std::vector<const char*>& out);
}
```

**Algorithm.** `sig::find` already exists and is correct (chunked 64 KB scan, wildcard mask,
trailing-wildcard trim). Add: a per-name memo so a second call is free; an ordered table so the
same pattern is only scanned once even when three offsets share a prologue; and a
`resolve_all()` at attach that fills `offsets::sig::*`.

**Acceptance.**
- With `tools/signatures.txt` present and correct, every module offset resolves and equals the
  hardcoded constant on the current build (assert equality, log a mismatch).
- With the file absent, every offset falls back and the run is otherwise identical.
- One deliberately broken pattern produces exactly one logged miss and no crash.

### M-04 — entity layer

**Purpose.** Turn the entity list into a flat, cache-friendly, per-frame view.

```cpp
struct EntityView {
    uintptr_t controller{0}, pawn{0};
    int   index{0}, health{0}, armor{0}, team{0}, flags{0};
    uint32_t weapon_def{0}; int clip{0}, reserve{0};
    bool  alive{false}, dormant{false}, scoped{false}, defusing{false};
    bool  visible{false};            // resolved on the game thread, once per pass
    float flash{0.f};
    Vector3 origin{}, eye{}, velocity{}, angles{}, punch{};
    float   sim_time{0.f};
    char    name[32]{};
    // bones are read lazily and only when a feature asks:
    bool    bones_valid{false};
    std::array<Vector3, 22> bones{};   // the 22 the topology needs
};
```

**Algorithm.**
1. Roster: `dwEntityList + 0x10` chunk array, 512-slot chunks, identity stride probed by `layout`
   (`0x70/0x78/0x80`). Walk only slots that resolve to a controller (team 2/3 and a pawn handle).
2. Per entity: **two** coalesced reads — one `0x120`-byte span covering
   `0x330…0x450` (scene ptr, health, life state, team, flags, velocity) and one `0x90`-byte span
   covering `0x1EB8…0x1F48` (spotted state, shots fired, scoped flag, defusing flag) — then a
   third read for the scene node's `0xC8…0xD8` origin/rotation. Controller block read separately,
   once per controller per pass.
3. Weapon chain: `m_pWeaponServices → m_hActiveWeapon → resolve_handle → def/clip/ammo`.
   Resolve once per pass, not per field.
4. Bones: only if `esp.skeleton || ragebot || trigger` needs them; one read per needed bone
   (`Vector3` at `arr + stride*i`), capped at 22.

**Acceptance.** ≤ 8 RPM per entity per pass; a 30-player server sustains 500 Hz with the game
thread under 250 µs p99; a dead player's `alive` flips within one pass.

### M-05 — prediction

**Purpose.** Aim where the target *will* be, not where the last packet left it.

```cpp
namespace pred {
struct Sample { float t; Vector3 origin, velocity; };
Vector3 position(const EntityView& e, float dt) {
    // linear with acceleration braking, clamped to the physics limits
    const Vector3 v = e.velocity;
    const float   s = clampf(dt, 0.f, 0.2f);
    return e.origin + v * s;             // + 0.5 a s² only if acceleration is derivable
}
float   travel_time(float distance, float speed = 3000.f);   // per-weapon from M-08
}
```

**Algorithm.** `dt = (local_tick - target_sim_tick) * tick_interval + oneway_latency`, clamped to
`[0, 0.2]`. Velocity is taken from `m_vecVelocity`, and a two-sample history (M-07) supplies
acceleration when available. Stop-velocity hysteresis: if `|v| < 5` for two samples, predict zero.

**Acceptance.** On a target strafing at 250 u/s across 20 m, aim error at 1 s of round trip drops
from ~250 u to < 40 u versus no prediction, measured by comparing `pred::position(e, dt)` against
the target's origin one tick later.

### M-06 — ragebot (rewrite)

**Purpose.** The rage path: pick the point that kills, prove it, then take it.

```cpp
namespace rage {
struct Config {
    bool enabled, auto_fire, team_check, visible_only, prefer_head;
    float fov{180.f}, max_distance{8192.f};
    int   min_hitchance{55}, min_damage{1};
    bool  multipoint{true},  multipoint_scale{false};   // scale by hitbox, not by model
    float point_scale{0.6f};
    bool  autowall{false};   float penetration_min_damage{40.f};
    int   selection{0};      // 0 lowest hp, 1 closest, 2 highest damage
    bool  backtrack{false};  float backtrack_ms{200.f};
    bool  double_tap{false}; // documented: not externally realisable; drives fire-rate only
};
struct Solution { bool valid; Vector3 angles; int bone; float hitchance; float damage; };
Solution solve(const Snapshot&, const Config&);
}
```

**Algorithm — in this order, no shortcuts.**
1. **Candidates.** Enemy, alive, not dormant, within `max_distance`, `fov` of current view
   (using `view::current()`).
2. **Point set per candidate.** From `hitbox` (M-07): for each of head, neck, chest, stomach,
   pelvis, and the four extremities — the hitbox OBB, its centre, and up to 4 multipoint samples at
   `scale × local extents`. `prefer_head` adds a priority bonus, it does not exclude.
3. **Damage per point.** `damage::estimate(weapon_def, point, distance, hitgroup, armor)`:
   base damage from the item table, range falloff `base * pow(range_modifier, distance/500)`,
   hitgroup multiplier (head 4.0 / chest 1.0 / stomach 1.25 / legs 0.75 as CS2 uses), armor
   reduction from `m_bPawnHasHelmet` + `m_iPawnArmor` by the ArmorRatio model. Reject under
   `min_damage`.
4. **Penetration.** If `autowall`, run `trace::penetrate(eye, point)` — a segment test against the
   coarse geometry set the client exposes: for external builds this is the honest weak point, so
   implement it as (a) N=8 sample points along the segment, each tested against enemy hitbox OBBs
   and against the *map's* brush AABBs recovered from `dwGameRules`-adjacent... **not available
   externally** — therefore: implement penetration estimation only as a *thickness heuristic*
   using the previously-known "wall between me and target" state from `spotted`, and label the
   feature **estimated** in the menu. Do not pretend to trace what cannot be traced.
5. **Hitchance.** `hc = P(hit)` from M-08's spread model sampled 64× in the weapon's cone projected
   at the point's distance, counting samples inside the point's hitbox OBB. Reject under
   `min_hitchance`.
6. **Selection.** Score by the configured mode, tie-break by hitchance, then by angular distance.
7. **Backtrack.** If enabled, consider the target's last N transforms from the history ring
   (up to `backtrack_ms`), pick the transform with the best `hc × damage`, and flag the solution as
   historical. **External truth:** the server will not accept a shot at a historical position
   unless the client's own interpolation window allows it — the client applies ~200 ms
   interpolation, so aiming at the newest *rendered* transform is what an external can actually do.
   Implement `backtrack` as "aim at the interpolation-consistent transform", and say so in the
   tooltip. A switch that claims more than the architecture can do is D-04 again.
8. **Fire.** Return the solution; the applier writes the view, then a pass later holds the mouse.

**Acceptance.**
- On a stationary bot at 15 m with an AK-47, `hc ≥ 95`, `damage ≥ 100` on head, one click.
- `min_damage` proven: set 101, a leg-only target is skipped; 40, it is taken.
- `visible_only` proven with the gate at `spotted`: a target behind a wall is skipped, one in the
  open is taken, both with the log showing which gate said what.
- No `SendInput` when `auto_fire` is false (assert: counter must be 0).

### M-07 — hitbox / history

**Purpose.** Real geometry instead of bone points.

```cpp
struct OBB { Vector3 centre, axes[3]; float half[3]; };
bool intersects(const OBB&, const Vector3& origin, const Vector3& dir, float& t_out);
bool inside(const OBB&, const Vector3& p);
OBB  hitbox_of(const EntityView&, int hitgroup);   // from bone transform + per-hitbox extents
```

**History ring.**
```cpp
struct Transform { float t; Vector3 origin; std::array<Vector3,22> bones; };
struct History { std::array<Transform, 32> frames; int head{0}, count{0}; };
void push(History&, const EntityView&, float t);      // game thread, once per pass
const Transform* at_time(const History&, float t);    // linear scan from newest
```
The ring is 32 × (22 bones + origin) ≈ 32 × 280 B = 9 KB per player; 64 players → 576 KB. Fine.

**Acceptance.** `intersects` returns true for a ray through a head OBB centre, false for one 10 u
outside, and never NaN for a degenerate OBB. History survives a respawn (cleared) and a teleport
(clamped by a 300 u jump check).

### M-08 — weapon model

**Purpose.** Every number the aim/rage/trigger needs, from item data, not constants.

```cpp
struct WeaponInfo {
    const char* name; int def;
    float damage, armor_ratio, range_modifier, range;
    float cycle_time;           // seconds between shots
    float spread, inaccuracy_stand, inaccuracy_move, inaccuracy_air, inaccuracy_crouch;
    float recoil_angle, recoil_magnitude;
    int   penetration;          // 0..3
    int   max_clip;
};
const WeaponInfo* by_def(int def);
float spread_cone(const WeaponInfo&, const EntityView& local, int shots, bool scoped);
float damage_at(const WeaponInfo&, float distance, int hitgroup, bool helmet, int armor);
```

**Algorithm.** A static table generated from `res/weapons.csv` (added in phase 5; the existing
`weapon.hpp` name table is the seed). Spread: `spread + inaccuracy * (1 + f(velocity) + g(air) +
h(crouch) + i(shots))`, matching the shape CS2 uses, with the constants from the table. Damage:
`damage * pow(range_modifier, distance / 500) * hitgroup_mul`, then armor:
`dmg = dmg * armor_ratio` when the hitgroup is armored, minus a floor as the game does.

**Acceptance.** Against the game's own numbers: AK-47 at 0 m headshot without helmet kills (143 >
100), AWP at 0 m chest kills, M4A4 at 30 m through armor does not one-tap, Glock at 50 m headshot
does not kill. Unit-test values embedded in the source as `static_assert`-adjacent runtime checks in
a `--selftest` mode.

### M-09 — triggerbot

**Purpose.** Fire on the frame the crosshair is on a killable point, with a human-plausible delay
that is a model, not a random.

```cpp
struct Config { bool enabled, on_key, team_check, head_only, scoped_only;
                int key; float delay_ms{80.f}, jitter_ms{30.f}, max_distance{8192.f};
                int min_hitchance{0}; bool wall_check; int wall_mode; };
```
**Algorithm.** Keep the existing arm-once/roll-once delay model (it is correct and the comment
explains why re-rolling biases early). Add: hitchance gate, head-only via the *hitbox* not a 2.5°
fov hack, `can_shoot()` via tick base, and a per-weapon `cycle_time` respect so a semi-auto is not
clicked faster than it can fire.

**Acceptance.** With a target crossing the crosshair at 400 u/s, exactly one shot per pass over the
crosshair, no double-fire on a pistol, no shot when scoped-only and not scoped.

### M-10 — anti-aim (make it real or delete it)

**Purpose.** Move where you aim without moving where you shoot.

```cpp
namespace aa {
struct Config { bool enabled; int pitch_mode, yaw_base, yaw_add;
                bool jitter; int jitter_range; bool desync; int desync_side;
                bool on_key; int key; };
void  compose(const Snapshot&, const Config&, Vector3& angles);
}
```
**Algorithm.** Compose, then `view::write()` through the same three-store path as aim. **Delete**
`send_packet` and every `fakelag` control from the menu: an external process cannot choke the
client's network stream, and a switch that cannot act is D-04. Replace the fakelag section with
**"Desync jitter"** (angle-based, real) and a **"Manual AA"** row (arrow keys offset yaw) which is
genuinely useful and genuinely implementable.

**Acceptance.** With AA enabled and standing still, `dwViewAngles` yaw differs from
`pawn::v_angle` yaw by the configured amount, visible in the diagnostics page; disabling restores
both to the aim path's value on the next pass.

### M-11 — movement

**Purpose.** Bunny hop, auto strafe, edge jump, without stealing the keyboard.

```cpp
namespace move {
struct Config { bool bhop, autostrafe, edge_jump, jump_hold; int bhop_key; float gain{1.f}; };
void step(const Snapshot&, const Config&);   // called once per pass
void panic_release();                        // releases only what it pressed
}
```
**Algorithm.** A `KeyOwnership` bitmask: `owned |= bit` when the cheat presses, `owned &= ~bit`
when the user presses the same key (the user wins, always). Autostrafe reads `m_vecVelocity` and
the view yaw, computes the perpendicular sign, and only taps the direction the user is not already
holding. Bhop: on `on_ground` rising edge, tap; `edge_jump`: on the ground→air transition with
speed > 250, tap. `panic_release` is called from the exit path and from `END`.

**Acceptance.** Holding `D` while autostrafe wants left → the cheat never releases `D`; on exit, no
key remains down (`GetAsyncKeyState` check in the selftest); bhop produces a jump on every landing
frame at 64 tick and at 128 tick.

### M-12 — ESP (rewrite, widen)

**Purpose.** Everything a player reads at a glance, drawn in ≤ 2 ms.

Elements to ship, all individually toggleable: box (full/corner, filled, gradient), skeleton,
head dot, health bar (numeric + segmented), armor bar, name, weapon (icon + name), ammo, distance,
money, flags (`scoped`, `defusing`, `flashed`, `armor`, `helmet`, `kit`, `reloading`, `planting`),
visibility state colours, dormant style, offscreen arrows, bomb timer + defuse countdown,
grenade trajectories (estimated, drawn as arcs with a "estimated" tag), dropped-weapon labels,
spectator list, radar in the corner, hit markers, damage log, and a keybind indicator strip.

**Acceptance.**
- 30 players, all elements on, ≤ 2.0 ms render p99 at 2560×1440.
- Nothing draws for a dormant player unless dormant style is on, and then it is visibly different.
- Offscreen arrows point correctly after a 180° flick (verified by screenshot in selftest).
- No draw call for a player behind the camera (w ≤ 0 rejected before the divide).

### M-13 — skinchanger

**Purpose.** Fallback paint attributes, plus knives and gloves, without touching the inventory.

```cpp
struct Config { bool enabled; int paint_kit, seed, stat_trak, quality; float wear;
                std::map<int,int> per_weapon; int knife_def; int glove_def; int glove_kit; };
```
**Algorithm.** Keep the existing `apply_one` (it writes the fallback fields correctly, including
`m_iItemIDHigh = 0xFFFFFFFF` so the client regenerates the item id). Add: knife model swap by
writing `m_iItemDefinitionIndex` on the active weapon when it is a knife, gloves by writing
`m_EconGloves` on the pawn, and a per-team variant map. Every write bumps a `generation` so a
config change repaints within one pass.

**Acceptance.** Choosing a kit in the menu changes the weapon in-hand within 300 ms; switching
weapons keeps the per-weapon kit; disabling restores the pre-cheat appearance for the weapons it
touched (recorded in a restore map).

### M-14 — overlay

**Purpose.** Show pixels over the game, in every display mode.

Two paths, selected at runtime:
- **DWM layered path** (windowed / borderless): existing design, `WS_EX_LAYERED | WS_EX_TOPMOST |
  WS_EX_TOOLWINDOW`, `DwmExtendFrameIntoClientArea(-1)`, `SetLayeredWindowAttributes` alpha 255,
  and a `DwmFlush` paced present.
- **Flip-model path** (exclusive fullscreen): a second top-level window created over the monitor,
  `DXGI_SWAP_EFFECT_FLIP_DISCARD`, `DXGI_SCALING_STRETCH`, `DXGI_PRESENT_ALLOW_TEARING` when the
  monitor supports it, `MakeWindowAssociated` not needed; present without vsync at the monitor's
  refresh.

Also required: `IDXGIFactory2::RegisterOcclusionStatusWindow` handling, device-lost recovery
(`DXGI_ERROR_DEVICE_REMOVED` → recreate everything, re-upload assets), resize (recreate RTV and
swapchain buffers on `WM_SIZE`, and follow the game's client rect on a 250 ms poll), multi-monitor
DPI (`SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)` already in `main.cpp`), and a
**bring-up panel** (D-01) that proves the pipeline before any feature draws.

**Acceptance.**
- Bring-up panel visible in windowed, borderless and exclusive fullscreen, screenshot-verified in
  all three.
- Alt-tab out and back: overlay returns within 2 frames, no stale rect.
- Monitor unplugged / resolution change: overlay recovers without a restart.
- Click-through: with the menu closed, a click on the game passes through (`WindowFromPoint`
  returns the game's HWND); with the menu open, it does not.

### M-15 — menu

See §5. Split `menu.cpp` (1,165 lines today) into `menu.cpp` (chrome, tabs, drag) plus one file per
page. Target ≤ 300 LOC per file.

### M-16 — diagnostics

```cpp
namespace diag {
void init(const char* exe_dir);          // opens claude.log, installs crash filter
void logf(Level, const char* fmt, ...);
struct Report { char build[32]; uint32_t game_build; bool sig_ok[32];
                Stats latency; int rpm_per_sec; int frames; int players;
                int offsets_resolved; char attach_path[16]; };
Report& report();
void write_report();                     // "Copy diagnostics" button writes to clipboard
}
```
A **Diagnostics** menu page: version block, game build, attach path used, per-offset resolved/fallback
table, sig misses, read latency p50/p99, RPM/s, frames drawn, snapshot age, and the last 200 log
lines with a copy button. Crash handler: `SetUnhandledExceptionFilter` → `MiniDumpWriteDump` into
`crashes/`, plus the last log tail appended as text.

**Acceptance.** Any failure in any module produces exactly one line naming the module, the address,
and the fallback taken. "Copy diagnostics" produces a block a bug report can carry.

### M-17 — scripting

See §6.

### M-18 — config

See §7.

---

## 5. Menu specification

Keep the visual language in `ui.hpp` — it is the best part of the project and it should not be
redesigned. Extend it.

**Chrome.** `kHeaderH 62`, `kFooterH 28`, `kSideW 184`, radius 8, palette unchanged. Default size
`884 × 700`. Draggable by header. Animated appearance. Footer shows: attach state, game build,
FPS, and the active profile name.

**Tabs (8).**
1. **Aim** — segmented sub-tabs: *Legit* / *Rage* / *Anti-aim* / *Trigger*. Per-weapon profile
   selector at the top (`Active weapon`, `Rifle`, `Pistol`, `Sniper`, `SMG`, `Shotgun`, `LMG`,
   `Knife`, `Global`).
2. **Visuals** — Players, World (bomb, grenades, dropped weapons, radar), Colours, Effects.
3. **Misc** — Movement, Fakelag (renamed honestly), Indicators, Spectator, Panic.
4. **Skins** — existing inventory browser, plus Knives and Gloves sub-tabs, plus "Randomise all".
5. **Keys** — the bind registry (keep), plus a per-bind mode selector (`Toggle` / `Hold` /
   `Off-key`), plus a "conflict" warning when two binds share a key.
6. **Scripts** — path input, load/unload/reload, loaded list, console, per-script enable.
7. **Config** — profiles, save/load/delete/duplicate, import/export as a share string, reset.
8. **Diagnostics** — M-16.

**Search** applies across the current page's sections (`ui::filter` already does this; keep it and
extend `begin_page()` to also match per-weapon context).

**Rules.**
- Every control must be wired (`D-04`). A control with no reader is a bug, not a placeholder.
- Every control gets a tooltip when its effect is non-obvious, written in the project's voice:
  short, exact, no hedging.
- Numeric controls show units. Sliders respect their real range, and clamping happens at the
  config boundary, not in the widget.
- Colour pickers: HSV wheel + alpha + hex + eyedropper (`ImGui::ColorPicker4` with
  `ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_PickerHueWheel`), with preset swatches.
- Per-weapon overrides get a "linked/unlinked" indicator so a user can tell whether they are
  editing the global or the override.

**Acceptance.** Every toggle in the tree read by at least one feature; `grep` proves it (the
implementer adds `tools/assert_wiring.py` that parses the menu for `&g_*cfg.*` and greps the
features for the same symbol — a mismatch fails the phase).

---

## 6. Lua API v2 — full surface

Sandbox unchanged (base/table/string/math/utf8, no io/os/package). Add an instruction budget
(`lua_sethook` counting every 1000 instructions; 2,000,000 per callback) and a memory cap
(`lua_setallocf` tracked, 32 MB) so a bad script cannot freeze the render thread.

**Tables.**

`client` — `on_event(name, fn)`, `on_paint(fn)`, `on_tick(fn)`, `log(fmt, ...)`,
`version()`, `time()`, `tick()`, `interval()`, `map()`, `fps()`, `enabled(feature)`,
`set(feature, value)`, `get(feature)`.

`entity` — `local()` → handle, `list()` → array of handles, `count()`, `by_index(i)`,
`by_handle(h)`, plus per-handle: `valid`, `alive`, `dormant`, `health`, `armor`, `team`, `name`,
`weapon_id`, `weapon_name`, `clip`, `reserve`, `scoped`, `defusing`, `has_helmet`, `has_defuser`,
`flash`, `origin`, `eye`, `velocity`, `angles`, `punch`, `shots_fired`, `distance`, `is_enemy`,
`is_visible`, `bone(name)`, `bones()`, `hitbox(name)` → table `{centre, axes, half}`.

`render` — `line`, `rect`, `filled_rect`, `rounded_rect`, `gradient_rect`, `circle`, `circle_filled`,
`triangle`, `text`, `text_outlined`, `measure`, `screen`, `clip_push`, `clip_pop`,
`world_to_screen(v)` → `x, y, on_screen`, `arrow(from, to, size, col)`.

`ui` — `checkbox`, `slider`, `combo`, `color`, `button`, `text`, `separator`, `same_line`,
`input`, with a per-script window (`ui.begin(id, x, y, w, h)` / `ui.end()`) or an inline mode that
draws into the menu's Scripts page.

`input` — `down(vk)`, `pressed(vk)`, `released(vk)`, `mouse_pos()`, `key_name(vk)`,
`bind(key)` where `key` is a `client.*` string.

`config` — `save(name)`, `load(name)`, `list()`, `get(path)`, `set(path, v)` with dotted paths
(`"aimbot.fov"`), validated against the schema.

`log` — `info`, `warn`, `error`, `clear`, and `log.on_line(fn)`.

**Events.** `paint_begin`, `paint_end`, `tick`, `round_start`, `round_end`, `player_spawn`,
`player_death`, `weapon_change`, `config_load`, `unload`.

**Hot reload.** A 500 ms `ReadDirectoryChangesW` watcher on `scripts/`; on change, re-execute the
changed file in a fresh environment and swap the callbacks, with the old ones unregistered first.
A syntax error leaves the previous script running and logs the line.

**Acceptance.** A reference script (`scripts/example.lua`, shipped) exercises every table,
draws an ESP skeleton, reads a config path, binds a key, and prints one log line per round; it runs
without error and is reloaded cleanly on save. A deliberately infinite loop is killed by the
budget in ≤ 50 ms and the render thread keeps drawing.

---

## 7. Config v2 — schema

```json
{
  "schema": 2,
  "meta": { "name": "default", "created": "2026-11-14T00:00:00Z", "build": 14197 },
  "aim": { "legit": { ... }, "rage": { ... }, "trigger": { ... }, "antiaim": { ... } },
  "profiles": {
    "rifle":   { "aim": {...}, "rage": {...} },
    "pistol":  { ... }, "sniper": { ... }, "smg": { ... }, "shotgun": { ... }, "lmg": { ... }
  },
  "esp": { "players": {...}, "world": {...}, "colors": {...} },
  "misc": { "movement": {...}, "indicators": {...} },
  "skins": { "enabled": true, "per_weapon": { "7": 180 }, "knife": {...}, "gloves": {...} },
  "binds": { "aimbot.enabled": { "key": 45, "mode": "toggle" } },
  "scripts": { "autoload": ["example.lua"] }
}
```

**Rules.**
- `schema` is read first. Unknown older → run the migration chain. Newer than the build → refuse,
  keep a `.broken` copy, log loudly.
- Every field is validated in one `validate()` pass before being applied; a rejected field reverts
  to its default and is named in the log, once per load.
- Save is atomic: temp file → `MoveFileEx(REPLACE_EXISTING)`; the previous file is kept as
  `<name>.bak`.
- Export/import as a share string: `zlib(json) → base64` with a `claude1:` prefix and a CRC.
- A "Reset to defaults" does a full struct replacement per feature and repaints skins.

**Acceptance.** A v1 config loads, migrates to v2, and every value that existed survives. A
deliberately corrupted file produces `.broken` + defaults + one log line. Importing an export
round-trips byte-identically.

---

## 8. Build system

```cmake
cmake_minimum_required(VERSION 3.20)
project(claude LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
# /W4 /permissive- /MP /utf-8 /Zc:__cplusplus, NOMINMAX, WIN32_LEAN_AND_MEAN, UNICODE
# Release: /O2 /GL /Gy /Gw, link /LTCG /OPT:REF /OPT:ICF, /DEBUG:NONE
# Static CRT (/MT) so the exe is standalone
# PCH: precompiled "pch.hpp" = <Windows.h> <d3d11.h> <dxgi1_6.h> <imgui.h> <cstdint> <array>
```

Targets: `claude` (exe), `lua54` (static), `imgui` (static lib from `vendor/imgui` + two backends),
`json` (header-only interface).

Post-build: stage `res/`, write `build_info.txt` with git hash + timestamp + msbuild version.
`build.bat` becomes a thin wrapper that locates VS via `vswhere` and configures `out/build/release`.

**Acceptance.** From a clean `out/`, one command produces a running exe with zero network access
(vendor only), zero warnings from `src/`, and a byte-identical size across two consecutive builds
(deterministic enough to compare).

---

## 9. Phases

Each phase ends with: build green, QA rows for that phase pass, changelog line, commit.

| # | phase | ships | exit test |
|---|---|---|---|
| 0 | repo + build | git init, `.gitignore`, deterministic build, `build_info.txt` | clean build from empty `out/` |
| 1 | **bring-up** | D-01 bring-up panel, D-06 view probe, overlay both paths, diagnostics skeleton | overlay visible in 3 display modes, screenshot |
| 2 | process layer | M-01, M-02 page cache, M-03 sig tier, D-07 worker probe, D-25 teardown | ≤ 6k RPM/s, sig table resolves, clean exit |
| 3 | snapshot | M-04 entity layer, seqlock publish, D-09/D-10/D-11 | 500 Hz pass under 250 µs p99 |
| 4 | math/geometry | M-05 prediction, M-07 OBB + history, M-08 weapon table | selftest numbers from M-08 |
| 5 | aim path | view::write unified, M-06 ragebot rewrite, M-09 trigger, D-02/D-03/D-04/D-05 | aim actually moves, no stray clicks |
| 6 | ESP | M-12 full element set, D-15 dormant/visibility | 2 ms frame at 30 players |
| 7 | movement/AA | M-11, M-10, D-12/D-13 | no key theft, AA changes the pawn angle |
| 8 | skins | M-13 knives/gloves/per-team, restore map | repaint < 300 ms, restore works |
| 9 | menu | §5 split + 8 tabs + per-weapon + diagnostics page | wiring assert passes |
| 10 | scripting | §6 full API, sandbox budget, hot reload | example script + runaway killed |
| 11 | config | §7 schema v2 + migration + export | v1 loads, corrupt handled |
| 12 | polish | indicators, radar, spectator, hitmarker, perf pass, docs | full QA matrix green |

**Sizing.** Phases 0–5 are the ones that make it *work*. 6–8 make it *complete*. 9–12 make it
*feel* like a product. Do not reorder 1 and 2 — every later phase is painful if the overlay cannot
be seen and the offsets cannot be proven.

---

## 10. QA matrix

Every row is a checkbox that is either verified with evidence (screenshot, log line, number) or
not done.

**Attach.** cold start with game running / game started after / game restarted / game closed mid-run
/ game closed and reopened / two instances of the game (pick the windowed one, log the choice).

**Display.** windowed 1080p / borderless 1440p / exclusive 2560×1440 / 4K / second monitor / DPI
125% / alt-tab 10× / monitor unplug.

**Aim.** stationary / strafing / jumping / crouching / behind wall / at 4000 u / pistol / AWP /
scoped / while reloading / while flashed / dead local / spectator.

**Trigger.** semi-auto (no double fire) / full-auto (one shot) / scoped-only / head-only /
delay 0 / delay 300 / jitter max.

**Movement.** bhop 64 tick / 128 tick / autostrafe left / right / user holding the same key / exit
while airborne (no stuck keys).

**Skins.** each category / knife / gloves / per-weapon override / disable restores / map change.

**ESP.** 30 players / dormant / offscreen / behind camera / name length 32 / unicode name.

**Scripts.** load / reload / syntax error / infinite loop / memory hog / error inside paint /
unload.

**Config.** save / load / v1 migrate / corrupt / export / import / reset.

**Stability.** 60 min idle / 60 min in a match / alt-tab spam / resolution change / 8 h soak with
allocator stats flat.

---

## 11. Risk register — technical only

| risk | probability | impact | mitigation |
|---|---|---|---|
| game patch moves offsets mid-development | high | build reads garbage | sig tier (M-03) + loud diagnostics; re-dump as phase 2 step 1 |
| `CCSGOInput + 0x508` is wrong | medium | aim writes go nowhere | D-06 probe decides at runtime, never assume |
| exclusive fullscreen cannot be overlaid | medium | no visuals for some users | flip-model path + documented borderless recommendation in the footer, not a modal |
| RPM page cache returns stale data | medium | ESP shows a frozen player | frame-stamped eviction, assert in debug |
| seqlock read tears a snapshot | low | one frame of garbage geometry | odd-counter check + retry; readers keep the last good frame |
| `SendInput` gets eaten by raw input | medium | aim/trigger do nothing | angle-write path is primary; input is auxiliary and its failure is logged |
| auto-strafe steals keys | medium | user cannot move | ownership bitmask, user always wins, panic release |
| skin write corrupts the item view | medium | crash on weapon switch | guard on `m_bInitialized`, write only the fallback fields, keep a restore map |
| Lua script freezes the UI | medium | menu unresponsive | instruction + memory budgets, hard error, script disabled |
| anti-cheat observes the external process | medium | account action | this is an external read/write tool; mitigation is behavioural (no thread in the game, no window title, no debug privileges), not architectural. Document it once in `README` as a fact, not a warning. |

---

## 12. Definition of done

1. `claude.exe` builds clean from an empty `out/` in one command, offline, zero `src/` warnings.
2. The bring-up panel is screenshot-verified in windowed, borderless and fullscreen.
3. The diagnostics page answers, without a debugger: which attach path, which offsets resolved by
   signature, which fell back, the game build, the pass latency p99, RPM/s, and the last error.
4. Aim moves the crosshair on screen. Proven, not assumed.
5. Rage kills. Proven on a stationary bot at 15 m with `hc ≥ 95`.
6. Trigger fires exactly once per acquisition, and zero `SendInput` when disabled.
7. Anti-aim actually changes the pawn's angle and is reachable from the game thread.
8. ESP draws 30 players in ≤ 2 ms with every element on.
9. Movement never steals a key, and exits with nothing held.
10. Skins apply in < 300 ms and restore.
11. Scripts run, reload, and cannot freeze the UI.
12. Config survives v1 → v2 with every value intact, and a corrupt file cannot produce a silent
    mix of defaults and garbage.
13. 60 minutes in a live match with no leak (working set ±10 MB), no missed present, no stuck
    input.
14. Every control in the menu is read by name somewhere in `src/features/`, verified by
    `tools/assert_wiring.py`.
15. `git log` shows one commit per phase with the phase's exit test in the message body.

---

## 13. The prompt

> Read `PROMPT_UPGRADE.md` in this repository in full before writing anything. It is the audit and
> the specification for a rewrite of `claude`, an external CS2 overlay at
> `C:\Users\Pichau\OneDrive\Desktop\CocoXixi\claude`. You are the implementing engineer.
>
> **Scope.** Rewrite the project to the target architecture in §3 and the module specs in §4–§9,
> phase by phase in the order in §10. Do not skip phases. Each phase must end with a green build
> (`cmake --build out/build/check --config Release --parallel`, exit 0, zero warnings from `src/`)
> and the QA rows for that phase verified with evidence.
>
> **Start here, in this exact order:**
> 1. `git init`, `.gitignore` for `out/ vendor/ tools/output*/ configs/ *.log`, commit the current
>    tree as `baseline` before changing a byte.
> 2. Phase 1 only: build the bring-up panel from D-01 and the `view::probe()` from D-06. Nothing
>    else. Prove the overlay draws pixels over the game in all three display modes, and prove which
>    of the three view-angle stores actually moves the crosshair. Report both results with
>    screenshots and log lines. Stop there and wait for confirmation before phase 2.
> 3. Then continue 2 → 12 without asking again, committing each phase.
>
> **Constraints that never bend:**
> - External only. No injection, no hooks in `cs2.exe`, no DLL, no driver.
> - One thread owns the process handle. The render thread never calls `ReadProcessMemory`.
> - All static addresses live in `src/process/offsets.hpp`. Nothing else defines an address.
> - Every defect D-00 … D-25 is either fixed or explicitly retired with a one-line justification in
>   the phase commit. A rewrite that reproduces a defect is a failed phase.
> - Every menu control must be read by a feature. If you cannot implement the behaviour behind a
>   control, delete the control — do not ship a switch that lies.
> - No placeholders, no `// TODO`, no stubs, no "the rest follows the same pattern". A phase ships
>   complete files.
> - Build output is written to a file and grepped, never piped through `Select-Object -First N`
>   (that kills the build and returns a false exit code).
> - Offsets for build 14197 are already in `src/process/offsets.hpp` and were verified against a
>   live dump on 2026-11-13. `csgo_input::m_v_angle = 0x508` is the one unverified value — phase 1
>   exists to settle it.
>
> **Deliverable per phase:** changed/new files written in full, the build command and its exit
> code, the QA evidence, and a commit. No summaries of intent — only shipped code and measured
> results.
>
> If a requirement in this document cannot be met by an external process, say so in one line in
> the commit body and implement the nearest thing that works, named honestly in the UI. Do not
> quietly ship the weaker version under the stronger name.
