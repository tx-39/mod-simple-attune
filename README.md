# mod-simple-attune

A lightweight, zero-clutter, pure-C++ item attunement module for **AzerothCore 3.3.5a** (inspired by Synastria's item attunement mechanic, built from scratch as an independent open-source project), paired with a featherweight **zero-`.MPQ`** client AddOn for live tooltip progress and Character Sheet progress bars.

No core patches. No server-side Lua engine (Eluna/ALE) required. No custom `.MPQ` or `Wow.exe` edits.

---

## Screenshots

<p align="center">
  <img src="attune-screenshot-01.png" alt="SimpleAttune Screenshot 1" width="48%" />
  <img src="attune-screenshot-02.png" alt="SimpleAttune Screenshot 2" width="48%" />
</p>

---

## Features

- **Pure, Zero-Menu Attunement Loop:** Equip Green+ armor, shields, relics, cloaks, rings, necks, or trinkets—play naturally, and once an item reaches 100%, permanently absorb **20%** of **every** stat at the engine level:
  - Primary stats (Strength, Agility, Stamina, Intellect, Spirit, Health, Mana)
  - Armor (with per-subclass balancing: Cloth/Misc/Cloaks `20%`, Leather `10%`, Mail `7%`, Plate `5%`, Shields `3%`)
  - All 6 Magic Resistances (Fire, Nature, Frost, Shadow, Arcane, Holy — `20%` default)
  - Secondary Combat Ratings (Crit, Hit, Haste, Dodge, Parry, Block, Expertise, Defense, Armor Pen, Resilience)
  - Power & Regen (Attack Power, Ranged AP, Spell Power, Per-School Spell Damage [Fire/Nature/Frost/Shadow/Arcane/Holy], Spell Penetration, Block Value, MP5, HP5) — including legacy passive `On Equip` spell bonuses
- **Primary Armor Class Rules:** Prevents Plate/Mail classes from double-dipping lower armor types:
  - Cloth classes → Cloth only
  - Leather classes → Leather only
  - Hunter / Shaman → Leather below req-level 40, Mail at 40+
  - Warrior / Paladin → Mail below req-level 40, Plate at 40+
  - Death Knight → Plate only
  - Cloaks, jewelry, off-hand frills, shields, and class relics work for all eligible classes.
- **Per-Variant Random Enchants:** Supports `of Power`, `of the Bear`, `of the Bandit`, etc. independently—base item stats count **once** per base item, while each attuned random-enchant variant adds **10%** (configurable).
- **No Weapons by Default:** Prevents runaway weapon-DPS scaling (`SimpleAttune.AllowWeapons = 0`).
- **Account-Wide & Level-Aware:** Shared across your account; only items your current character can equip apply stats. Level-0 quest rewards automatically inherit the quest's minimum level.
- **Full Attune XP System:**
  - **No last-hit required:** Group/raid kills, pet/totem kills, and tagged kills all award Attune XP (instance-wide in dungeons/raids even if dead when the boss dies; 100 yards in Open World & Battlegrounds).
  - **Equal XP splitting & quality scaling:** Attune XP splits evenly across all equipped unattuned items (already-attuned items never soak XP), and required XP scales with both item level and quality.
  - **Level-independent:** Grey and red mobs alike grant their full mob-level Attune XP (skips `CREATURE_FLAG_EXTRA_NO_XP` mobs, critters, pets, totems, and guardians).
  - **Rank & Instance Difficulty multipliers:** Configurable scaling for Rare/Elite/Rare-Elite/Dungeon & Raid Bosses and 5N/5H/10N/15N/10H/25N/25H instances.
  - **Quest Attune XP & Auto-Rewards:** Quests grant full Attune XP based purely on quest level (repeatable non-daily/non-weekly quests grant XP on first turn-in only) and auto-attune all eligible non-weapon reward choices.
  - **PvP Support:** Enemy player kills grant Elite-equivalent Attune XP.
- **Anti-Exploit Hardened:** Automatically locks the 2-hour dungeon BoP trade timer and 2-hour vendor refund timer the exact moment an item finishes attuning for the first time (already-attuned duplicates remain tradeable/refundable).
- **Playerbots Friendly:** Automatically ignores headless Playerbots while crediting real players for group/raid kills landed by bots.
- **Zero-`.MPQ` Client AddOn (`SimpleAttune`):** Displays `Attuned XP XX.XX%`, `Attuned (active)`, `Attuned (inactive)`, `Not Attuned (other class)`, or `No Attunable Stats` right on item tooltips, plus vertical green progress bars on Character Sheet slots.

---

## Tested Environments

| Environment | Repository / Branch | Tested Commit | Date |
| :--- | :--- | :--- | :--- |
| **Stock AzerothCore** | [`azerothcore/azerothcore-wotlk`](https://github.com/azerothcore/azerothcore-wotlk) (`master`) | [`c03c8ca00e60`](https://github.com/azerothcore/azerothcore-wotlk/commit/c03c8ca00e60e868a234d01a4c111f1aa9de95e1) | 2026-12-30 |
| **Playerbots Core Fork** | [`mod-playerbots/azerothcore-wotlk`](https://github.com/mod-playerbots/azerothcore-wotlk) (`Playerbot`) | [`020e207d73eb`](https://github.com/mod-playerbots/azerothcore-wotlk/commit/020e207d73eb66a1b69abce654df262aba905259) | 2026-12-15 |
| **mod-playerbots** | [`mod-playerbots/mod-playerbots`](https://github.com/mod-playerbots/mod-playerbots) (`master`) | [`43b4ac648533`](https://github.com/mod-playerbots/mod-playerbots/commit/43b4ac6485330712854280fb476ba8fbf5188350) | 2026-12-15 |

Also verified working alongside `mod-solo-lfg` and `mod-aoe-loot`.

---

## Installation

1. Clone this repository into your AzerothCore `modules/` directory:
   ```bash
   cd azerothcore-wotlk/modules
   git clone https://github.com/tx-39/mod-simple-attune.git
   ```
2. Recompile AzerothCore (bare-metal CMake or `docker compose build`).
3. Copy `conf/mod_simple_attune.conf.dist` to your server's `etc/modules/mod_simple_attune.conf` and tweak any rates/percentages to taste.
4. Copy `client/SimpleAttune` into your WoW 3.3.5a client's `Interface/AddOns/` directory (make sure **"Load out of date AddOns"** is enabled on the Character Select screen).
5. Start `worldserver` — all required character database tables (`account_item_attune`, `character_attune_repeatable`, `character_attune_rate`) are created automatically on first startup (and base SQL is also provided in `data/sql/db-characters/base/`).

---

## In-Game Commands

| Command | Permission | Description |
| :--- | :--- | :--- |
| `.attune` / `.attune stats` | Player | Displays active/total attuned items and all permanent stat bonuses. |
| `.attune list` | Player | Lists Attuned XP progress for currently equipped eligible gear. |
| `.attune check <itemLink \| itemId>` | Player | Inspects an item's attunement status and exact 2-decimal stat breakdown. |
| `.attune sync` | Player | Recalculates bonuses and re-syncs tooltip data to the client AddOn. |
| `.attune rate <number>` | GM (2+) | Sets this character's personal Attuned XP multiplier (`0` resets to server default). |

---

## License

MIT License — see [`LICENSE`](LICENSE).

---

## Credits

This module and its client companion AddOn were developed using **Google Gemini AI**.
