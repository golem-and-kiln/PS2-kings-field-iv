<div align="center">
  <h1>King's Field IV (PS2) — Golem Project</h1>
  <p>Vibe coded &amp; customized by <a href="https://github.com/sheeshfr"><b>SheeshFr</b></a></p>
</div>

---

**`kf4ps2-golem`** is the private Golem repository for **King's Field IV / King's Field: The Ancient City** (PS2), housing the native PC port source tree (`game/`, `port/`, `patches/`), updated to upstream `Voicedrew11/holyland` (`05447408`), together with all custom SheeshFr / Golem gameplay, HUD, bestiary, equipment, and input systems for **Golem Play**.

> **History Note:** Commit [`5d2aa42`](https://github.com/sheeshfr-mods/kf4ps2-golem/commit/5d2aa42f5908177a67ce828eef268ff2259568e2) on `main` preserves the full pre-rebase snapshot of the working port before merging upstream `Voicedrew11/holyland` `05447408`.

## Upstream Attribution

Instead of linking this private repository as a formal GitHub fork, upstream credit is documented explicitly here:

- **Holyland PC Port:** Built upon the work of **[Voicedrew11](https://github.com/Voicedrew11/holyland)** (`main` @ `05447408`) and the Holyland contributors.
- **Matching PS2 Decompilation:** Built on **[kfiv-decomp](https://github.com/Voicedrew11/kfiv-decomp)** (`decomp/`).
- **Graphics Subsystem:** Built on **[Arntzen-Software/parallel-gs](https://github.com/Arntzen-Software/parallel-gs)** (`third_party/parallel-gs/`).

## Custom SheeshFr / Golem Systems Included

- **Combat, Enemy & Balance Overhaul:** `game/mod_combat_overhaul.c`, `port/include/port/mod_combat_overhaul.h`, enemy stun/balance/poison tweaks, floating HP bars + resistance badges, and expanded `patches/game/*.patch` gameplay/AI hooks.
- **Diegetic Bestiary:** `game/bestiary.c`, `port/platform/bestiary.c`, `port/overlay/bestiary_view.cpp`, `tests/bestiary_test.c`.
- **Dark Souls-Style Equipment UI & Icons:** `game/equip_ui.c`, `port/overlay/equip_ui_view.cpp`, `port/overlay/kf4_item_icons.cpp`, `port/overlay/kf4_menu_art.cpp`, `port/overlay/kf4_diegetic.h`.
- **Quick Slots:** `game/quick_slots.c`, `port/platform/quick_slots.c`, `port/overlay/quick_slots_view.cpp`, `tests/quick_slots_test.c`.
- **In-Game Key Config & Options:** `game/ingame_config.c`, `port/overlay/ingame_config_view.cpp` (integrated alongside upstream's unified SDL3 4-slot bindings & RmlUi F1 Player Menu).
- **Weapon Sets Extensions & Mouse Lead:** `game/weapon_sets.c` enhancements, `port/platform/mouse_lead.c`, `tests/mouse_lead_test.c`.
- **Portable Data & Windowing:** Portable `userdata/` discovery beside the executable (`port/overlay/settings.c`, `port/platform/savestate.c`), `window_height = 0` borderless window support, and custom `satin_veil.blend` / `i9008.mod` assets.

## Upstream Improvements Merged (`05447408`)

- **SDL3 (`3.4.20`) & RmlUi Player Menu (`F1`):** Unified SDL3 input/windowing, RmlUi F1 settings/cheats/mods overlay + notices (`port/ui/`), and 4-slot controller layouts (`port/sdk/controller_layouts.c`).
- **Scene & Retro Renderers:** Upstream `port/gs/scene/`, retro CRT/VHS shader options, `attack_tracking.c`, `sidestep_room.c`, `hands`, `saves.c` / `save_files.c`, `hud_fade.c`, `menu_pointer.c`, and multi-language (`en`/`fr`/`de`/`it`/`es`/`ja`) string support (`port/text/*.inc`).

## Building Locally (Windows — WinLibs Clang + Ninja)

1. Clone submodules `decomp` (`Voicedrew11/kfiv-decomp`) and `third_party/parallel-gs` (`Arntzen-Software/parallel-gs`).
2. Download the SDL3 `3.4.20` MinGW dev kit (`SDL3-devel-3.4.20-mingw.zip`) and pass `-DSDL3_DIR=<path>/x86_64-w64-mingw32/lib/cmake/SDL3` and `-DKF4_GLSLANG=<path/to/glslangValidator.exe>` (plus `-DCMAKE_RC_COMPILER=llvm-windres.exe` if building in a path with spaces/apostrophes):
   ```powershell
   cmake --preset windows-clang -DSDL3_DIR=... -DKF4_GLSLANG=... -DCMAKE_RC_COMPILER=.../llvm-windres.exe
   cmake --build out/windows-clang
   ctest --test-dir out/windows-clang --output-on-failure
   ```
3. Supply your own legally dumped retail **King's Field: The Ancient City (USA)** PS2 ISO at runtime.

## Legal & Licensing Notice

- **Golem / SheeshFr Additions:** Licensed under the **GNU General Public License v3.0** — see [`LICENSE`](LICENSE).
- **Upstream Holyland Base:** Licensed under the **MIT License** — see [`UPSTREAM_LICENSE_MIT.txt`](UPSTREAM_LICENSE_MIT.txt).
- **No Retail Game Data:** This repository contains **zero** retail PS2 ISOs, extracted disc assets, saves, or compiled runtime executables.
