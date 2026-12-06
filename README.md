# Medabots NX (`medabots-nx`) - Triple Edition

> **Nintendo Switch Homebrew Port**  
> Ported and optimized for the Nintendo Switch by **Niecks90** (v0.3.0).

Native static recompilation port of **Medabots: Rokusho Version**, **Medabots: Metabee Version**, and **Medabots: Rokusho Expansion** (Game Boy Advance) for the **Nintendo Switch**, powered by [gbarecomp](https://github.com/mstan/gbarecomp) and matching decompilation projects ([rommerhacks/medabots-rokusho](https://github.com/rommerhacks/medabots-rokusho), [medabot-decomp](https://github.com/lucasderksen/medabot-decomp), and [jvsdm/medabots-expansion](https://github.com/jvsdm/medabots-expansion)).

The game ROMs and Nintendo GBA BIOS are **not included**. You must provide your own legally dumped copies.

---

<p align="center">
  <img src="switch/icon.png" alt="Medabots NX Icon" width="180"/>
</p>

---

## What's New in v0.3.0 (Triple Edition + Full QoL Suite)

- **3-in-1 Triple Edition Support**: Adds **Medabots: Rokusho Expansion** (`expansion.gba`, up to 32 MB expanded ROMs) alongside **Rokusho** (`rokusho.gba` / `rom.gba`) and **Metabee** (`metabee.gba`) in a single `.nro`.
- **Boot Version Selector Menu**: When 2 or 3 supported ROMs are present on the SD card, a controller-driven launcher lets you pick which edition to boot (with `Save Found` / `New Game` status and `last_game` memory). If only 1 ROM is present, it boots immediately.
- **In-Game QoL Overlay Menu (Hold `-` for ~450 ms)**:
  - **Per-Version Save States (5 Slots)**: Strictly isolated per edition under `savestates/rokusho/`, `savestates/metabee/`, and `savestates/expansion/`.
  - **Display & Video Filters**: `Pixel-Perfect 3:2`, `Full Height 3:2`, `Classic 4:3`, `Stretch 16:9`; `Nearest`, `Bilinear`, `Sharp 4x`, and `GBA LCD Grid`; plus `GBA Color Correction`.
  - **RPG & Performance Options**: `Fast-Forward Speed` (`1x` / `2x` / `3x`), `FPS Counter` (synced with `R3`), `Audio`, `VSync` (defaults to `Off`), and `CPU Boost`.
  - **System Actions**: `Resume Game`, `Reset Game`, `Switch Game` (returns to Boot Selector), and `Exit to Homebrew Menu`.
- **100% Backward-Compatible Saves**: `save/rokusho.sav` and `save/metabee.sav` remain untouched, and Expansion uses `save/expansion.sav`.

---

## Installation & SD Card Layout

1. Download `medabots_nx.nro` from the [Latest Release](https://github.com/Niecks90/medabots-nx/releases).
2. Place your legally dumped game ROMs and BIOS in `sdmc:/switch/medabots_nx/`:
   - **Medabots: Rokusho Version (USA)**: `rokusho.gba` (or `rom.gba`)
     - Size: `8,388,608` bytes (8 MB) | SHA-1: `c4572428ea97b302f699a3b4eba2a1f0e87c1c9c`
   - **Medabots: Metabee Version (EUR / USA)**: `metabee.gba`
     - Size: `8,388,608` bytes (8 MB) | SHA-1: `cd3d674e88f40a0707b150c4293588a659001d29` (EUR) or `fee2d1db994e1a13fc2bc9943198136192412185` (USA)
   - **Medabots: Rokusho Expansion**: `expansion.gba`
     - Size: `<= 32 MB` (compiled/patched to match the `generated_expansion/` build)
   - **GBA BIOS**: `gba_bios.bin`
     - Size: `16,384` bytes | SHA-1: `300c20df6731a33952ded8c436f7f186d25d3492`
3. Example SD card layout:
   ```text
   /switch/medabots_nx/
    ├── medabots_nx.nro       (The game executable)
    ├── rokusho.gba           (Medabots: Rokusho Version ROM)
    ├── metabee.gba           (Medabots: Metabee Version ROM)
    ├── expansion.gba         (Medabots: Rokusho Expansion ROM)
    ├── gba_bios.bin          (Retail GBA BIOS)
    ├── config.txt            (Auto-generated & updated by the QoL menu)
    ├── save/
    │    ├── rokusho.sav      (Save data for Rokusho)
    │    ├── metabee.sav      (Save data for Metabee)
    │    └── expansion.sav    (Save data for Expansion)
    └── savestates/
         ├── rokusho/         (slot_1.state .. slot_5.state)
         ├── metabee/         (slot_1.state .. slot_5.state)
         └── expansion/       (slot_1.state .. slot_5.state)
   ```

> [!TIP]
> For optimal stability and access to full system RAM, launch this homebrew using **Title Override** (hold `R` while launching any installed game from the Switch main menu) rather than Applet Mode (Album).

---

## Controls

| Switch Button | Action |
|---|---|
| **D-Pad / Left Stick** | Character Movement & Menu Navigation |
| **A** | Confirm / Interact / Speak |
| **B** | Cancel / Run / Back |
| **L / ZL** | Open Medawatch / Quick Status |
| **R / ZR** | Robattle Stats / Info |
| **+ (Start)** | Field Menu / Pause |
| **- (Short Tap)** | Robattle Log / Submenu (`SELECT`) |
| **- (Hold ~450 ms)** | **Open / Close QoL Overlay Menu** |
| **R3 (Right Stick Click)** | **Toggle FPS Counter on/off** |
| **+ and - Held Together** | **Exit cleanly to Homebrew Menu** |

---

## Building from Source

Building requires Linux with [devkitPro](https://devkitpro.org/) and the `devkitA64` / `devkitARM` toolchains installed:

```bash
# 1. Clone repository recursively
git clone --recursive https://github.com/Niecks90/medabots-nx.git
cd medabots-nx

# 2. Place clean matching ROMs
cp /path/to/medabots_rokusho.gba decomp/baserom.gba
cp /path/to/medabots_metabee.gba decomp_metabee/baserom.gba
# Optional for Triple Edition: place expansion.gba in repo root, or place ROMs in expansion_src/roms/

# 3. Generate static recompilation shards
./generator.sh

# 4. Build Nintendo Switch NRO
./build_switch.sh
```

The resulting `medabots_nx.nro` will be output in `build/`.

---

## Credits

- **[gbarecomp](https://github.com/mstan/gbarecomp)** by **mstan** — GBA static recompilation framework and runtime.
- **[medabots-expansion](https://github.com/jvsdm/medabots-expansion)** by **jvsdm** — Medabots: Rokusho Expansion.
- **[medabots-rokusho](https://github.com/rommerhacks/medabots-rokusho)** by **rommerhacks** — Medabots: Rokusho Version C decompilation.
- **[medabot-decomp](https://github.com/lucasderksen/medabot-decomp)** — Medabots: Metabee Version decompilation.
- **Nintendo Switch Port & QoL Suite** by **Niecks90**.

---

## Copyright & Legal Disclaimer

* This project is an unofficial, non-commercial fan-made port for preservation and educational purposes.
* **No copyrighted files, proprietary assets, game ROMs, or BIOS binaries are contained within this repository or its releases.**
* All trademarks, game titles, characters, and assets are property of their respective owners:
  - **Medabots** is a registered trademark of Imagineer Co., Ltd., Natsume Inc., Nelvana, and Kodansha.
  - **Nintendo Switch** and **Game Boy Advance** are registered trademarks of Nintendo Co., Ltd.
