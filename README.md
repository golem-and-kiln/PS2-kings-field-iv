<div align="center">
  <h1>King's Field IV (PS2) — Golem Project</h1>
  <p>Vibe coded &amp; customized by <a href="https://github.com/sheeshfr"><b>SheeshFr</b></a></p>
</div>

---

**`kf4ps2-golem`** is the private Golem repository for **King's Field IV / King's Field: The Ancient City** (PS2), housing the native PC port source tree (`game/`, `port/`, `patches/`), and custom SheeshFr / Golem gameplay, HUD, bestiary, equipment, and input overhauls for **Golem Play**.

## Upstream Attribution

Instead of linking this private repository as a formal GitHub fork, upstream credit is documented explicitly here:

- **Holyland PC Port:** Built upon the work of **[Voicedrew11](https://github.com/Voicedrew11/holyland)** and the Holyland contributors.
- **Matching PS2 Decompilation:** Built on **[kfiv-decomp](https://github.com/Voicedrew11/kfiv-decomp)** (`decomp/`).
- **Graphics Subsystem:** Built on **[Arntzen-Software/parallel-gs](https://github.com/Arntzen-Software/parallel-gs)** (`third_party/parallel-gs/`).

## Custom SheeshFr / Golem Systems Included

- **Combat, Enemy & Balance Overhaul:** `game/mod_combat_overhaul.c`, `port/include/port/mod_combat_overhaul.h`, and expanded `patches/game/*.patch` gameplay/AI hooks.
- **Diegetic Bestiary:** `game/bestiary.c`, `port/platform/bestiary.c`, `port/overlay/bestiary_view.cpp`, `tests/bestiary_test.c`.
- **Dark Souls-Style Equipment UI & Icons:** `game/equip_ui.c`, `port/overlay/equip_ui_view.cpp`, `port/overlay/kf4_item_icons.cpp`, `port/overlay/kf4_menu_art.cpp`, `port/overlay/kf4_diegetic.h`.
- **Quick Slots:** `game/quick_slots.c`, `port/platform/quick_slots.c`, `port/overlay/quick_slots_view.cpp`, `tests/quick_slots_test.c`.
- **In-Game Key Config & Options:** `game/ingame_config.c`, `port/overlay/ingame_config_view.cpp`.
- **Weapon Sets Extensions & Mouse Lead:** `game/weapon_sets.c` enhancements, `port/platform/mouse_lead.c`, `tests/mouse_lead_test.c`.
- **Custom Model / Menu Assets:** `data/models/satin_veil.blend` and `data/menu/{equip,select,select2}/i9008.mod`.

## Building Locally (Windows — Clang + Ninja)

1. Clone submodules `decomp` (`Voicedrew11/kfiv-decomp`) and `third_party/parallel-gs` (`Arntzen-Software/parallel-gs`).
2. Configure using `CMakePresets.json` (`windows-clang`):
   ```bash
   cmake --preset windows-clang
   cmake --build --preset windows-clang
   ```
3. Supply your own legally dumped retail **King's Field: The Ancient City (USA)** PS2 ISO at runtime.

## Legal & Licensing Notice

- **Golem / SheeshFr Additions:** Licensed under the **GNU General Public License v3.0** — see [`LICENSE`](LICENSE).
- **Upstream Holyland Base:** Licensed under the **MIT License** — see [`UPSTREAM_LICENSE_MIT.txt`](UPSTREAM_LICENSE_MIT.txt).
- **No Retail Game Data:** This repository contains **zero** retail PS2 ISOs, extracted disc assets, saves, or compiled executables.
