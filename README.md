<div align="center">
  <h1>King's Field IV (PS2)</h1>
  <h3>Golem PC Port</h3>
  <p>Modded &amp; customized by <a href="https://github.com/sheeshfr"><b>SheeshFr</b></a></p>
  <p><a href="https://github.com/Golem-and-Kiln/golem"><img src="https://raw.githubusercontent.com/Golem-and-Kiln/golem/main/src/Assets/golem-logo.png" alt="Golem Logo" width="80" /></a></p>
  <p><a href="https://github.com/Golem-and-Kiln/golem"><b>Play it via Golem NOW!</b></a></p>
</div>

---

> **Fork & Upstream Note:** Unlike other repositories in this organization, this repository does **not** include a **Kiln Decomp**. Instead, **`Golem PC Port/`** is a modded fork built on top of **[Voicedrew11/holyland](https://github.com/Voicedrew11/holyland)** (native PC port) and **[Voicedrew11/kfiv-decomp](https://github.com/Voicedrew11/kfiv-decomp)** (matching PS2 decompilation). For the vanilla decompilation or the upstream PC port itself, please visit those upstream repositories directly.

## Upstream Attribution

- **Holyland PC Port:** Built upon the work of **[Voicedrew11](https://github.com/Voicedrew11/holyland)** and the Holyland contributors.
- **Matching PS2 Decompilation:** Built on **[Voicedrew11/kfiv-decomp](https://github.com/Voicedrew11/kfiv-decomp)**.
- **Graphics Subsystem:** Built on **[Arntzen-Software/parallel-gs](https://github.com/Arntzen-Software/parallel-gs)**.

## Custom SheeshFr Systems Included (`Golem PC Port/`)

- **Combat, Enemy &amp; Balance Overhaul:** `game/mod_combat_overhaul.c`, `port/include/port/mod_combat_overhaul.h`, and expanded `patches/game/*.patch` hooks.
- **Diegetic Bestiary:** `game/bestiary.c`, `port/platform/bestiary.c`, `port/overlay/bestiary_view.cpp`, `tests/bestiary_test.c`.
- **Dark Souls-Style Equipment UI &amp; Icons:** `game/equip_ui.c`, `port/overlay/equip_ui_view.cpp`, `port/overlay/kf4_item_icons.cpp`, `port/overlay/kf4_menu_art.cpp`, `port/overlay/kf4_diegetic.h`.
- **Quick Slots:** `game/quick_slots.c`, `port/platform/quick_slots.c`, `port/overlay/quick_slots_view.cpp`, `tests/quick_slots_test.c`.
- **In-Game Key Config &amp; Options:** `game/ingame_config.c`, `port/overlay/ingame_config_view.cpp`.
- **Weapon Sets Extensions &amp; Mouse Lead:** `game/weapon_sets.c` enhancements, `port/platform/mouse_lead.c`, `tests/mouse_lead_test.c`.
- **Custom Model / Menu Assets:** `data/models/satin_veil.blend` and `data/menu/{equip,select,select2}/i9008.mod`.

## Building Locally (Windows — Clang + Ninja)

```bash
git submodule update --init --recursive
cd "Golem PC Port"
cmake --preset windows-clang
cmake --build --preset windows-clang
```

## Legal & Clean-Room Notice

This repository contains **no copyrighted game assets, retail PS2 ISO images, or Sony BIOS/SDK files**. Supply your own lawfully dumped copy locally to build or play.
