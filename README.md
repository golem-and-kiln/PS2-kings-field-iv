<div align="center">
  <h1>King's Field IV (PS2) &mdash; Kiln Decomp &amp; Modded PC Port</h1>
  <p>Vibe coded &amp; customized by <a href="https://github.com/sheeshfr"><b>SheeshFr</b></a></p>
</div>

---

**`kf4ps2`** houses the native PC port and custom **SheeshFr** gameplay, HUD, bestiary, equipment, and input overhauls for **King's Field IV / King's Field: The Ancient City** (PS2).

| Folder | Purpose |
|---|---|
| **[`Kiln Decomp/`](Kiln%20Decomp/)** | Documents the upstream matching PS2 decompilation base (**[Voicedrew11/kfiv-decomp](https://github.com/Voicedrew11/kfiv-decomp)**, checked out at `Modded PC Port/decomp/`). |
| **[`Modded PC Port/`](Modded%20PC%20Port/)** | Native PC port source tree (`game/`, `port/`, `patches/`, `data/`, `tests/`, `CMakeLists.txt`) and custom SheeshFr overhaul systems. |

## Upstream Attribution

- **Holyland PC Port:** Built upon the work of **[Voicedrew11](https://github.com/Voicedrew11/holyland)** and the Holyland contributors.
- **Matching PS2 Decompilation:** Built on **[kfiv-decomp](https://github.com/Voicedrew11/kfiv-decomp)**.
- **Graphics Subsystem:** Built on **[Arntzen-Software/parallel-gs](https://github.com/Arntzen-Software/parallel-gs)**.

## Custom SheeshFr Systems Included (`Modded PC Port/`)

- **Combat, Enemy &amp; Balance Overhaul:** `game/mod_combat_overhaul.c`, `port/include/port/mod_combat_overhaul.h`, and expanded `patches/game/*.patch` hooks.
- **Diegetic Bestiary:** `game/bestiary.c`, `port/platform/bestiary.c`, `port/overlay/bestiary_view.cpp`, `tests/bestiary_test.c`.
- **Dark Souls-Style Equipment UI &amp; Icons:** `game/equip_ui.c`, `port/overlay/equip_ui_view.cpp`, `port/overlay/kf4_item_icons.cpp`, `port/overlay/kf4_menu_art.cpp`, `port/overlay/kf4_diegetic.h`.
- **Quick Slots:** `game/quick_slots.c`, `port/platform/quick_slots.c`, `port/overlay/quick_slots_view.cpp`, `tests/quick_slots_test.c`.
- **In-Game Key Config &amp; Options:** `game/ingame_config.c`, `port/overlay/ingame_config_view.cpp`.
- **Weapon Sets Extensions &amp; Mouse Lead:** `game/weapon_sets.c` enhancements, `port/platform/mouse_lead.c`, `tests/mouse_lead_test.c`.
- **Custom Model / Menu Assets:** `data/models/satin_veil.blend` and `data/menu/{equip,select,select2}/i9008.mod`.

## Building Locally (Windows &mdash; Clang + Ninja)

`ash
git submodule update --init --recursive
cd "Modded PC Port"
cmake --preset windows-clang
cmake --build --preset windows-clang
`

## Legal & Clean-Room Notice

This repository contains **no copyrighted game assets, retail PS2 ISO images, or Sony BIOS/SDK files**. Supply your own lawfully dumped copy locally to build or play.