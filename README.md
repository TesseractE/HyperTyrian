# HyperTyrian v1.0

**A native port of OpenTyrian (patched for full Tyrian 2000 support) for the Mattel HyperScan console** (Sunplus SPG290 / S+Core 7 @ 108 MHz, 16 MB SDRAM).

Features full Episodes 1–5 + Timed Battle, native OPL2 FM music & SFX audio, 2-Player Arcade support, FAT32 USB persistent saves, instant In-RAM Quicksaves, Christmas Mode trigger, and **read-only Mattel X-Men RFID IntelliCard integration**!

> **Note on Game Data:** This repository and its precompiled releases contain **no copyrighted Tyrian 2000 game data or HyperScan BIOS files**. Tyrian 2000 was released as freeware by World Tree Games / Eclipse Productions (available free on GOG.com and archives) — you only need to supply the 82 Tyrian 2000 data files to play.

---

## Quick Start (No Compiling Required)

Download the precompiled binaries from the **[GitHub Releases](https://github.com/TesseractE/HyperTyrian/releases)** page:

- **`HyperTyrian-v1.0-USB.zip`** *(Default — Recommended for easy setup)*: Precompiled USB-boot `HYPER.EXE` + `USBLoaderCD.iso` + guides.
- **`HyperTyrian-v1.0-CD-Binaries.zip`**: Precompiled standalone CD-ROM `HYPER.EXE` + guides for burning a self-contained game disc.

### Option A: USB Boot Setup (Default)

1. Format a USB flash drive as **FAT32**.
2. Extract **`HyperTyrian-v1.0-USB.zip`** to the root of your USB flash drive. This creates:
   ```text
   apps/
     HYPRTYR/
       HYPER.EXE
   ```
3. Copy your **82 Tyrian 2000 data files** (`.lvl`, `.dat`, `.shp`, `.snd`, `.mus`, `.pic`, `.hdt`, `demo.*`, etc. — lowercase or uppercase) directly into `apps/HYPRTYR/` alongside `HYPER.EXE`.
4. Burn **`USBLoaderCD.iso`** (included in the zip) to a CD-R (see the **CD-R Burning Warning** below!).
5. Plug the USB flash drive into the HyperScan's USB port, insert the `USBLoaderCD`, and power on. Select **HYPRTYR** from the loader menu.

> ### ⚠️ Important Warning: USB Flash Drive Power / Brownouts
> The Mattel HyperScan's internal USB port supplies limited current. Drawing power for a USB flash drive (whether for **USB Boot** or for **USB persistent saves on the CD version**) can cause voltage droop ("brownouts"), resulting in **screen flickering, audio glitches, or random lockups**.
>
> **Fix:** Use a **powered USB Y-splitter cable** to feed external 5V USB power to your flash drive while connecting data to the HyperScan.
> - Recommended Y-Splitter on Amazon: **[USB 2.0 Y-Splitter Power Cable](https://www.amazon.com/dp/B072LLMKJF?ref=ppx_yo2ov_dt_b_fed_asin_title&th=1)**

---

### Option B: Burning a Standalone Bootable CD-R

If you want a self-contained HyperTyrian CD-R that boots directly from the HyperScan BIOS (with the USB port used *only* for optional persistent saves):

1. Download **`HyperTyrian-v1.0-CD-Binaries.zip`** from [Releases](https://github.com/TesseractE/HyperTyrian/releases) and extract `HYPER.EXE`, `README.TXT`, and `RFID_CARDS.TXT` into a new folder.
2. Copy all **82 Tyrian 2000 data files** into that same folder (85 files total in the root).
3. Create a **single-session ISO9660** disc image (for example with **ImgBurn → Build Mode** or `xorriso`):
   - **File System:** Strict **ISO9660** (Level 1 or Level 3, standard uppercase `A-Z 0-9 _` filenames — `HyperTyrian` automatically maps the 9 strict-ISO9660 renamed Tyrian 2000 files like `SHAPES_.DAT` and `NEWSH_0.SHP`..`NEWSH_7.SHP` so Episode 4 and all sprite banks load 100%).
   - **Volume Label:** `XM_HYPERTYRIAN` *(required if you also want the Flick emulator to auto-select the X-Men RFID card set)*.
   - **Mode:** `Mode 1 / 2048` (single session, finalized).
4. Burn the ISO in **ImgBurn** using:
   - **Write Type:** `DAO / SAO` (Disc-At-Once)
   - **Write Speed:** Lowest speed your burner supports (e.g. `4x`–`10x`)
   - **Verify:** Enabled

> ### ⚠️ Critical CD-R Media Warning: Do NOT Use AZO Dye CD-Rs!
> **Avoid dark-blue AZO dye CD-Rs** (such as Verbatim DataLifePlus / Mitsubishi Chemical Corp. AZO). While AZO discs work well on PCs and some other retro consoles, the Mattel HyperScan's budget optical pickup frequently fails to focus/track on dark-blue AZO dye — spinning for 1–2 minutes before showing `INSERT DISC`.
>
> **Use silver/gold phthalocyanine CD-Rs** (such as **Plasmon Data Systems** blanks) instead.

---

## HyperScan-Specific Additions

### 1. Controller Mapping (Controllers 1 & 2)
| Context | Input | Action |
| :--- | :--- | :--- |
| **Menus & Shop** | Analog Stick | Move cursor / navigate menus / scroll shop lists |
| | `GREEN` or `START` | Confirm / Select / Buy |
| | `BLUE` | Back / Cancel |
| | `RED` | Switch Rear Weapon Mode (weapon shop) / Backspace (name entry) |
| | `LT` / `RT` | Adjust weapon upgrade power (`-` / `+`) or flip pages |
| | `LS` / `RS` | Jump ±5 pages in the in-game RFID guide |
| | `YELLOW` | Insert default pilot name (`HYPERSCAN`) during name entry |
| **In-Game Flight** | Analog Stick | Steer ship (full analog responsiveness) |
| | `GREEN` | Primary Fire (Front + Rear Weapons) |
| | `RED` | Switch Rear Weapon Mode |
| | `YELLOW` or `LS` | Fire Left Sidekick |
| | `BLUE` or `RS` | Fire Right Sidekick |
| | `START` | Open In-Game Pause / Setup / RAM Quicksave Menu |
| | `SELECT + LT` | Instant RAM Quicksave |
| | `SELECT + RT` | Instant RAM Quickload |
| **2P CPU Wingman** *(no Pad 2)* | `LT` | Switch CPU P2 to **Loose Formation** (or **Flank Fire** in Steel Dragon) |
| | `RT` | Switch CPU P2 to **Tight Formation** (or **Focus / Boss Charge Shot** in Steel Dragon) |
| | `LT + RT` | Command CPU P2 to **Merge / Detach Steel Dragon** |
| | `RED` | Switch CPU P2's rear weapon firing mode (just like Single Player) |
| **Name Entry** *(High Scores & Save Slots)* | Analog `UP` / `DOWN` | Roll active character slot (with analog deflection & hold acceleration) |
| | Analog `LEFT` / `RIGHT` | Move between character slots |
| | `LT` / `RT` | Jump character groups (`SPACE` / `A` / `N` / `0` / `-`) |
| | `GREEN` / `YELLOW` / `RED` | Lock & next slot / Insert space / Backspace |
| | `START` / `BLUE` | Confirm anytime / Cancel (Arcade mode remembers last entered name) |

### 2. Persistent USB Saves & In-RAM Quicksaves
- **FAT32 USB Flash Drive Saves:** Automatically reads/writes `TYRIAN.SAV` (campaign slots + high scores), `OPENTYR.CFG` (settings), and `HYPRRFID.DAT` (permanent RFID shop unlocks) on the root of a FAT32 USB stick. *(Remember to use a powered Y-splitter!)*
- **No USB Stick Required:** If no USB drive is attached, HyperTyrian boots cleanly without hanging; progress and RFID unlocks stay active in RAM for the session.
- **Instant In-RAM Quicksaves:** Press **`SELECT + LT`** to snapshot your exact state to SDRAM and **`SELECT + RT`** to restore (also accessible from the `START` pause menu).

### 3. Christmas Mode Trigger (No Internal Clock)
Because the HyperScan has no real-time clock, hold **both `RED` and `GREEN`** on Controller 1 while the game boots through the `HYPERTYRIAN v1.0 - SYSTEM INITIALIZATION` screen to trigger the classic Christmas Mode prompt (`TYRIANC.SHP` & `VOICESC.SND`).

### 4. SDRAM Asset Caching & Custom Loading Screens
- Preloads core assets (`TYRIAN.PIC`, `TYRIAN.HDT`, `MUSIC.MUS`, tilesets, and episode sprite banks) into the HyperScan's 16 MB SDRAM with native Tyrian-styled loading screens and automatic cross-episode cache eviction, eliminating mid-level CD seek stutters.

### 5. Read-Only X-Men RFID Card Integration
HyperTyrian reads official Mattel HyperScan **X-Men IntelliCards** (Game ID 3, Type 1 Topaz RFID tags) in **strictly READ-ONLY mode** — your cards are **never** written to or modified.

- **Starter Gear Available Immediately:** USP Talon, Pulse-Cannon, Vulcan Cannon, Multi-Cannon (Rear), Standard MR-9, Structural & Advanced Integrity Fields, and Mini-Missile.
- **105 Unlockable Shop Items:** All remaining Tyrian 2000 ships, front/rear weapons, shields, generators, and sidekicks are hidden until unlocked by tapping their matching X-Men card on the scanner (in the shop, menus, or mid-flight!).
- **100% Completable with Standard Black Series Cards (#001–#057):** Nothing is locked behind the Toys R Us Promo card (`P01`).
- **Session Bonus Cards (3 Uses Per Physical Card UID Per Session):** Selected cards award instant Bonus Credits (+2,500 to +20,000 CR) and/or Full Armor + Shield Restoration.
- **In-Game Guide:** Browse the full list directly on your TV under **Title Screen → Instructions → HyperScan / RFID**, or view the complete table (including all 61 unreleased Red Series / alternate cards for MAME & Flick) in **[RFID_CARDS.TXT](RFID_CARDS.TXT)**.

<details>
<summary><strong>Complete Released X-Men Black Series + Promo Card List (58 Cards)</strong></summary>

| Prnt# | RFID | Rarity | Card Name | Unlocks & Session Bonuses (3x/session) |
| :--- | :--- | :--- | :--- | :--- |
| 001 | `xmen001` | Starter (1-Dot) | Wolverine | Ship: Gencore Phoenix; Weapon: Multi-Cannon |
| 002 | `xmen031` | Starter (1-Dot) | Lady Deathstrike | Weapon: Laser; Sidekick: Single Shot Option |
| 003 | `xmen042` | Starter (1-Dot) | Adamantium Claws | Weapon: Protron; Weapon: Vulcan Cannon (Rear) |
| 004 | `xmen054` | Starter (1-Dot) | Big Chill | Weapon: Missile Launcher; Sidekick: Satellite Marlo |
| 005 | `xmen072` | Starter (1-Dot) | Cyborg Assault | Generator: Advanced MR-12; Shield: Gencore Low Energy Shield |
| 006 | `xmen116` | Starter (1-Dot) | Strength Room | Weapon: Protron (Rear); Sidekick: Side Ship; +2,500 Cash (3x/sess) |
| 007 | `xmen002` | Rare (2-Dot) | Ultimate Wolverine | Ship: MicroCorp Stalker-B; Sidekick: Charge Cannon; +10,000 Cash (3x/sess) |
| 008 | `xmen003` | Rare (2-Dot) | Storm | Weapon: Lightning Cannon; Sidekick: Vulcan Shot Option |
| 009 | `xmen005` | Rare (2-Dot) | Cyclops | Weapon: Zica Laser; Sidekick: Companion Ship Gerund |
| 010 | `xmen013` | Rare (2-Dot) | Iceman | Weapon: Dragon Frost; Sidekick: Protron Cannon Indigo |
| 011 | `xmen017` | Rare (2-Dot) | Jean Grey/Phoenix | Ship: Gencore II; Weapon: Mega Pulse |
| 012 | `xmen021` | Rare (2-Dot) | Magneto | Ship: MicroCorp Stalker; Shield: MicroCorp HXS Class A |
| 013 | `xmen018` | Rare (2-Dot) | Ultimate Jean Grey/Phoenix | Generator: Advanced MicroFusion; Shield: MicroCorp HXS Class B; Sidekick: Protron Cannon Tangerine; +10,000 Cash (3x/sess) |
| 014 | `xmen027` | Rare (2-Dot) | Mystique | Ship: PeteZoomer; Weapon: Rear Mega Pulse |
| 015 | `xmen035` | Rare (2-Dot) | Omega Red | Ship: Red Dragon; Sidekick: Zica Flamethrower |
| 016 | `xmen037` | Common (1-Dot) | Blob | Ship: U-Ship; Sidekick: Mint-O-Ship |
| 017 | `xmen082` | Ultra (3-Dot) | Adamantium Mayhem | Ship: Prototype Stalker-C; Weapon: Atomic RailGun |
| 018 | `xmen083` | Ultra (3-Dot) | Sun Burst | Weapon: Hyper Pulse; Sidekick: Beno Wallop Beam; Weapon: Dragon Flame |
| 019 | `xmen084` | Ultra (3-Dot) | Devastating Optic Blast | Weapon: Widget Beam; Sidekick: Zica SuperCharger |
| 020 | `xmen088` | Ultra (3-Dot) | Super Freeze | Weapon: Guided Micro Bombs; Sidekick: MicroSol FrontBlaster II |
| 021 | `xmen090` | Ultra (3-Dot) | Mental Bolt | Generator: Gravitron Pulse-Wave; Sidekick: Companion Ship Quicksilver |
| 022 | `xmen092` | Ultra (3-Dot) | Shrapnel | Ship: Nort Ship; Weapon: NortShip Super Pulse |
| 023 | `xmen097` | Ultra (3-Dot) | Spinning Death | Weapon: NortShip Spreader; Weapon: NortShip Spreader B |
| 024 | `xmen095` | Ultra (3-Dot) | Rapid Fire Destruction | Weapon: Heavy Missile Launcher; Weapon: Rear Heavy Missile Launcher |
| 025 | `xmen099` | Ultra (3-Dot) | Lethal Injection | Weapon: Heavy Guided Bombs; Sidekick: BattleShip-Class Firebomb |
| 026 | `xmen100` | Ultra (3-Dot) | Gravity Press | Ship: The Stalker 21.126; Sidekick: Beno Protron System -B- |
| 027 | `xmen043` | Common (1-Dot) | Accelerated Healing | Shield: MicroCorp LXS Class A; Sidekick: MicroBomb; Restore Armor+Shield (3x/sess) |
| 028 | `xmen044` | Common (1-Dot) | Thunder n' Lightning | Weapon: Starburst; Sidekick: MegaMissile |
| 029 | `xmen045` | Common (1-Dot) | Hover Hold | Ship: Storm; Sidekick: Companion Ship Warfly |
| 030 | `xmen046` | Common (1-Dot) | Vapor-eyes | Weapon: Needle Laser; Weapon: Protron Z |
| 031 | `xmen047` | Common (1-Dot) | Cool Head | Generator: Gencore Custom MR-12; Sidekick: Dual Shot Option |
| 032 | `xmen055` | Common (1-Dot) | Below Zero | Shield: MicroCorp LXS Class B; Sidekick: Post-It Mine |
| 033 | `xmen056` | Common (1-Dot) | Cold Shoulder | Weapon: Sonic Wave; Sidekick: MicroSol FrontBlaster |
| 034 | `xmen057` | Common (1-Dot) | Telekinesis | Shield: MicroCorp LXS Class C; Sidekick: Phoenix Device |
| 035 | `xmen058` | Common (1-Dot) | Mind Swipe | Weapon: Fireball; Sidekick: Companion Ship Warfly B |
| 036 | `xmen059` | Common (1-Dot) | Mental Shield | Shield: MicroCorp LXS Class D; Sidekick: HotDog |
| 037 | `xmen060` | Common (1-Dot) | Metal Whip | Weapon: Mega Cannon; Sidekick: Plasma Storm |
| 038 | `xmen061` | Common (1-Dot) | Magnetic Shield | Shield: Gencore High Energy Shield; Sidekick: MegaLaser |
| 039 | `xmen062` | Common (1-Dot) | Magnetic Force | Weapon: Banana Blast; Sidekick: Beno Protron System -A- |
| 040 | `xmen063` | Common (1-Dot) | Metal Pull | Weapon: Banana Blast Rear; Sidekick: Zica FlameThrower |
| 041 | `xmen068` | Common (1-Dot) | Illusionist | Ship: USP Fang; Sidekick: Companion Ship Gerund B |
| 042 | `xmen069` | Common (1-Dot) | Body Double | Weapon: Scatter Wave; Sidekick: Companion Ship Quicksilver B |
| 043 | `xmen070` | Common (1-Dot) | Morph | Ship: Gencore Maelstrom; Sidekick: Rum Bottle |
| 044 | `xmen073` | Common (1-Dot) | Cyber Strike | Weapon: Rear Laser; Sidekick: Companion Ship Battle |
| 045 | `xmen074` | Common (1-Dot) | Cybernetic Reflexes | Ship: MicroCorp Stalker-A; Sidekick: Companion Ship Battle B |
| 046 | `xmen078` | Common (1-Dot) | Carbonadium Coils | Weapon: HotDog; Sidekick: Companion Ship Gerund C |
| 047 | `xmen079` | Common (1-Dot) | Death Factor | Weapon: HotDog Rear; Sidekick: Companion Ship Quicksilver C |
| 048 | `xmen080` | Common (1-Dot) | Unmovable | Ship: Pretzel Pete; Sidekick: Companion Ship Warfly C |
| 049 | `xmen081` | Common (1-Dot) | Belly Flop | Weapon: Fireball Rear; Sidekick: Companion Ship Battle C |
| 050 | `xmen102` | Rare (2-Dot) | Adamantium Skeleton | Shield: MicroCorp HXS Class C; Sidekick: Companion Ship Quicksilver D; Restore Armor+Shield (3x/sess) |
| 051 | `xmen103` | Rare (2-Dot) | Superhuman Resistant | Shield: Advanced MicroCorp HXS; Sidekick: Companion Ship Warfly D; Restore Armor+Shield (3x/sess) |
| 052 | `xmen104` | Rare (2-Dot) | Resurrect! | Ship: SuperCarrot; Weapon: Rear Mega Cannon; Restore Armor+Shield (3x/sess) |
| 053 | `xmen105` | Rare (2-Dot) | Half as Nice | Weapon: Starburst Rear; Weapon: Guided Micro Bombs Rear; +5,000 Cash (3x/sess) |
| 054 | `xmen106` | Rare (2-Dot) | Triple Strike | Weapon: Sonic Impulse; Weapon: Sonic Impulse Rear; +5,000 Cash (3x/sess) |
| 055 | `xmen109` | Rare (2-Dot) | Professor X | Generator: Standard MicroFusion; Ship: DragonWing; +5,000 Cash + Restore Armor+Shield (3x/sess) |
| 056 | `xmen114` | Rare (2-Dot) | Danger Room | Ship: Gencore II-B; Weapon: Rear Guided Bombs; +5,000 Cash (3x/sess) |
| 057 | `xmen115` | Rare (2-Dot) | Cerebro | Ship: The Stalker; Weapon: Protron Wave; +5,000 Cash (3x/sess) |
| P01 | `xmen032` | Promo (TRU) | Ultimate Lady Deathstrike | **Mega Bonus:** +20,000 Cash + Restore Armor+Shield (3x/sess); also unlocks Rum Bottle, Dragon Flame & Protron Cannon Tangerine |

*See [RFID_CARDS.TXT](RFID_CARDS.TXT) for Section 2 (61 unreleased Red Series / alternate Ultimate cards for MAME & Flick).*

</details>

---

## Original Tyrian 2000 / OpenTyrian Bugs Fixed

- **Original Tyrian 2000 Ship Sprite Defects Repaired on Load (`src/sprite.c`):** Fixed broken/corrupted pixel artifacts present in the original Tyrian 2000 `TYRIAN.SHP` / `TYRIANC.SHP` data for the **PeteZoomer**, **Gencore II**, and **Christmas SuperCarrot** ships automatically on load.
- **Ship Specs / Shop Out-of-Bounds Crash (`src/game_menu.c`):** Fixed an out-of-bounds sprite lookup in `draw_ship_illustration()` when previewing certain unlocked ships (`W15` / `W18`) with all shop items unlocked.
- **Scrollable Long Shop Lists & Datacubes (`src/game_menu.c`):** Added smooth scrolling for Datacube text and for shop categories when more than 6 items are unlocked simultaneously via RFID cards.

---

## Emulator Quick-Start (Flick & MAME)

If you want to test HyperTyrian on PC before burning a disc:

- **Flick Emulator** *(Recommended — full audio, 60 fps, RFID card panel, virtual USB saves)*:
  ```bash
  flick --bios hyperscan.bin --cd HyperTyrian.iso --usb saves.img
  ```
  Because the disc volume label is `XM_HYPERTYRIAN`, Flick automatically filters its `F1` RFID card panel to the X-Men card set (press `Enter` to place a card on the reader, `F2` to remove it).
- **MAME** *(Video-only `hyprscan` driver)*:
  ```bash
  # Convert your ISO to CHD first: chdman createcd -i HyperTyrian.iso -o HyperTyrian.chd
  mame hyprscan -cdrom HyperTyrian.chd
  ```
  All MAME-unemulated S+Core rotate opcodes (`ror`/`rol`/`rori`/`roli`) are audited out of `HYPER.EXE` on every build.

---

## Known Limitations & Tips

- **2-Player Arcade:** Supported with two HyperScan controllers connected; both players share the same controller layout listed above.
- **Ending Animation (`TYREND.ANM`):** Because `TYREND.ANM` is ~3.2 MB, it is excluded from the 6 MB SDRAM asset cache and streams directly from CD/USB when played.
- **Controller Responsiveness:** If a USB flash drive is connected without a powered Y-splitter, I²C controller polling can occasionally glitch during heavy USB/CD reads — a powered Y-splitter resolves both video flicker and I²C brownouts.

---

## Building from Source

Requires the `score-elf-gcc` 14.3.0 cross-compiler (build script included in [`tools/hyperscan/build-score-toolchain.sh`](tools/hyperscan/build-score-toolchain.sh)) and `ppcasm/score-sdk`.

```bash
# Official standalone CD-ROM binary (build_hyperscan/HYPER.EXE)
make -f Makefile.hyperscan -j4 && make -f Makefile.hyperscan audit

# USB Boot binary (build_hyperscan_usb/HYPER.EXE)
make -f Makefile.hyperscan BUILD=build_hyperscan_usb EXTRA_CFLAGS=-DHS_USB_ASSETS_TEST -j4
make -f Makefile.hyperscan BUILD=build_hyperscan_usb EXTRA_CFLAGS=-DHS_USB_ASSETS_TEST audit
```

The `audit` target automatically verifies zero MAME-unemulated S+Core rotate opcodes (`ror`/`rol`/`rori`/`roli`), zero GCC 14 S+Core struct-by-value `r0`-return codegen bugs, and zero broken big-endian `libgcc.a` soft-fp objects.

---

## Credits & License

- **OpenTyrian** is licensed under the **GNU General Public License v2+**. See [`COPYING`](COPYING).
- **Tyrian & Tyrian 2000** original game data © Eclipse Productions / World Tree Games (released as freeware; not included in this repository).
- Built for Mattel HyperScan using `score-elf-gcc` 14.3.0 and ChaN FatFs.
