# mod-simple-attune

A lightweight, zero-clutter, pure-C++ item attunement module for **AzerothCore 3.3.5a** (inspired by Synastria's item attunement mechanic, built completely from scratch as an independent open-source project), paired with a tiny **zero-`.MPQ`** client AddOn for live tooltip XP percentages and Character Sheet progress bars.

## Features
- **Zero menus & zero `.MPQ` patches:** Equip Green+ armor/jewelry, play the game, and permanently absorb **20%** of **every** stat (Primary, Armor, Crit, Hit, Haste, Dodge, Parry, Block, Block Value, Expertise, Defense, Armor Pen, Resilience, AP/RAP, Spell Power, MP5, HP5) — including passive `On Equip` spell stats.
- **Smart Armor Balancing:** Cloth/Misc/Cloaks `20%`, Leather `10%`, Mail `7%`, Plate `5%`, Shields `3%` (all configurable).
- **Primary Armor Class Rules:** Enforces class-appropriate armor progression (Cloth→Cloth, Leather→Leather, Hunter/Shaman→Leather `<40` / Mail `>=40`, Warrior/Paladin→Mail `<40` / Plate `>=40`, Death Knight→Plate). Cloaks, Jewelry, Shields, and Relics work for all eligible classes.
- **Per-Variant Random Enchants:** Supports `"of Power"`, `"of the Bear"`, `"of the Bandit"`, etc. independently — base item stats count **once** per base item, while each attuned random enchant variant adds **10%** (configurable).
- **No Weapons by Default:** Prevents weapon DPS runaway (`SimpleAttune.AllowWeapons = 0`).
- **Account-Wide & Level-Aware:** Shared across your account; only items your current character can equip apply stats (`Attuned (active)` vs `Attuned (inactive)` vs `Not Attuned (other class)`). Level-0 quest rewards automatically inherit the quest's minimum level.
- **Full Attune XP Overhaul:**
  - **No last-hit required:** Group/raid kills, pet/totem kills, and tagged kills all grant full Attune XP (instance-wide in dungeons/raids even if dead on boss kill; 100 yds in Open World & Battlegrounds).
  - **Level-independent:** Grey and red mobs alike grant their full mob-level Attune XP (skips `NO_XP` spawners, critters, pets, totems, and guardians).
  - **Rank & Difficulty Scaling:** Multipliers for Rare/Elite/Rare-Elite/Dungeon & Raid Bosses and 5N/5H/10N/15N/10H/25N/25H instances.
  - **Quest Attune XP & Auto-Rewards:** Quests grant full Attune XP based purely on quest level (repeatable non-daily quests grant XP on first turn-in only) and auto-attune all eligible non-weapon reward choices.
  - **PvP Support:** Enemy player kills grant Elite-equivalent Attune XP.
- **Playerbots Friendly:** Automatically ignores headless Playerbots while crediting real players for group/raid kills landed by bots.

## Commands
- `.attune` / `.attune stats` — Display active/total attuned items and all permanent stat bonuses.
- `.attune list` — Display Attuned XP progress for currently equipped eligible gear.
- `.attune sync` — Recalculate stats and re-sync tooltip data to the client AddOn.
- `.attune rate <value>` *(GM)* — Adjust this character's personal Attuned XP multiplier live (`0` to reset to server default).

## Installation
1. Clone this repository into `azerothcore-wotlk/modules/mod-simple-attune`.
2. Recompile AzerothCore and copy `conf/mod_simple_attune.conf.dist` to `etc/modules/mod_simple_attune.conf`.
3. Copy `client/SimpleAttune` into your WoW 3.3.5a `Interface/AddOns/` directory. *(Database tables are created automatically on first startup.)*
