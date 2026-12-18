# mod-simple-attune

A lightweight, zero-clutter, Synastria-inspired item attunement module for **AzerothCore 3.3.5a** with a tiny zero-`.MPQ` client AddOn for live tooltip XP percentages and Character Sheet progress bars.

## Features
- **Zero menus / zero `.MPQ` patches:** Equip Green+ armor/jewelry, kill mobs, and absorb 20% of **all** stats permanently (Primary, Armor with subclass nerf, Crit, Hit, Haste, Dodge, Parry, Block, Expertise, Defense, Armor Pen, Resilience, AP/RAP, Spell Power, MP5, HP5).
- **Armor balance:** Cloth/Misc 20%, Leather 10%, Mail 7%, Plate 5%, Shields 3% (all configurable).
- **No weapons** by default (prevents weapon DPS runaway).
- **Account-wide & smart filtering:** Only items usable by your current character apply stats; others show `Attuned (inactive)`.
- **Quest reward auto-attune:** Completing a quest attunes all eligible non-weapon rewards (even unchosen choices), and Level-0 quest rewards inherit the quest's minimum level.
- **Playerbots friendly:** Automatically ignores headless Playerbots while still awarding kill credit when bots land killing blows.
- **Commands:** `.attune`, `.attune stats`, `.attune list`, `.attune sync`, `.attune rate <value>` (GM).

## Installation
1. Clone this repository into `azerothcore-wotlk/modules/mod-simple-attune`.
2. Recompile AzerothCore and copy `mod_simple_attune.conf.dist` to `mod_simple_attune.conf`.
3. Copy `client/SimpleAttune` into your WoW 3.3.5a `Interface/AddOns/` directory.
