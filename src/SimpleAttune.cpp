#include "SimpleAttune.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "Item.h"
#include "ItemEnchantmentMgr.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "QuestDef.h"
#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <unordered_set>

using namespace Acore::ChatCommands;

namespace
{
    struct StatAccumulator
    {
        double str = 0, agi = 0, sta = 0, intel = 0, spi = 0;
        double armor = 0, health = 0, mana = 0;
        double ap = 0, rap = 0, sp = 0, spPen = 0, mp5 = 0, hp5 = 0, bv = 0;
        std::array<double, MAX_SPELL_SCHOOL> schoolSp{};
        double resHoly = 0, resFire = 0, resNature = 0, resFrost = 0, resShadow = 0, resArcane = 0;
        std::array<double, MAX_COMBAT_RATING> ratings{};
    };

    bool IsPassiveStatAura(AuraType aura)
    {
        switch (aura)
        {
            case SPELL_AURA_MOD_ATTACK_POWER:
            case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
            case SPELL_AURA_MOD_DAMAGE_DONE:
            case SPELL_AURA_MOD_HEALING_DONE:
            case SPELL_AURA_MOD_POWER_REGEN:
            case SPELL_AURA_MOD_REGEN:
            case SPELL_AURA_MOD_HEALTH_REGEN_IN_COMBAT:
            case SPELL_AURA_MOD_SHIELD_BLOCKVALUE:
            case SPELL_AURA_MOD_RATING:
            case SPELL_AURA_MOD_STAT:
            case SPELL_AURA_MOD_RESISTANCE:
            case SPELL_AURA_MOD_INCREASE_HEALTH:
            case SPELL_AURA_MOD_INCREASE_ENERGY:
                return true;
            default:
                return false;
        }
    }

    void AccumulateItemStat(StatAccumulator& acc, uint32 statType, int32 val, double pct)
    {
        if (val <= 0)
            return;
        double scaled = static_cast<double>(val) * pct;
        switch (statType)
        {
            case ITEM_MOD_MANA:                     acc.mana += scaled; break;
            case ITEM_MOD_HEALTH:                   acc.health += scaled; break;
            case ITEM_MOD_AGILITY:                  acc.agi += scaled; break;
            case ITEM_MOD_STRENGTH:                 acc.str += scaled; break;
            case ITEM_MOD_INTELLECT:                acc.intel += scaled; break;
            case ITEM_MOD_SPIRIT:                   acc.spi += scaled; break;
            case ITEM_MOD_STAMINA:                  acc.sta += scaled; break;
            case ITEM_MOD_DEFENSE_SKILL_RATING:     acc.ratings[CR_DEFENSE_SKILL] += scaled; break;
            case ITEM_MOD_DODGE_RATING:             acc.ratings[CR_DODGE] += scaled; break;
            case ITEM_MOD_PARRY_RATING:             acc.ratings[CR_PARRY] += scaled; break;
            case ITEM_MOD_BLOCK_RATING:             acc.ratings[CR_BLOCK] += scaled; break;
            case ITEM_MOD_HIT_MELEE_RATING:         acc.ratings[CR_HIT_MELEE] += scaled; break;
            case ITEM_MOD_HIT_RANGED_RATING:        acc.ratings[CR_HIT_RANGED] += scaled; break;
            case ITEM_MOD_HIT_SPELL_RATING:         acc.ratings[CR_HIT_SPELL] += scaled; break;
            case ITEM_MOD_CRIT_MELEE_RATING:        acc.ratings[CR_CRIT_MELEE] += scaled; break;
            case ITEM_MOD_CRIT_RANGED_RATING:       acc.ratings[CR_CRIT_RANGED] += scaled; break;
            case ITEM_MOD_CRIT_SPELL_RATING:        acc.ratings[CR_CRIT_SPELL] += scaled; break;
            case ITEM_MOD_HASTE_MELEE_RATING:       acc.ratings[CR_HASTE_MELEE] += scaled; break;
            case ITEM_MOD_HASTE_RANGED_RATING:      acc.ratings[CR_HASTE_RANGED] += scaled; break;
            case ITEM_MOD_HASTE_SPELL_RATING:       acc.ratings[CR_HASTE_SPELL] += scaled; break;
            case ITEM_MOD_HIT_RATING:
                acc.ratings[CR_HIT_MELEE] += scaled;
                acc.ratings[CR_HIT_RANGED] += scaled;
                acc.ratings[CR_HIT_SPELL] += scaled;
                break;
            case ITEM_MOD_CRIT_RATING:
                acc.ratings[CR_CRIT_MELEE] += scaled;
                acc.ratings[CR_CRIT_RANGED] += scaled;
                acc.ratings[CR_CRIT_SPELL] += scaled;
                break;
            case ITEM_MOD_RESILIENCE_RATING:
                acc.ratings[CR_CRIT_TAKEN_MELEE] += scaled;
                acc.ratings[CR_CRIT_TAKEN_RANGED] += scaled;
                acc.ratings[CR_CRIT_TAKEN_SPELL] += scaled;
                break;
            case ITEM_MOD_HASTE_RATING:
                acc.ratings[CR_HASTE_MELEE] += scaled;
                acc.ratings[CR_HASTE_RANGED] += scaled;
                acc.ratings[CR_HASTE_SPELL] += scaled;
                break;
            case ITEM_MOD_EXPERTISE_RATING:         acc.ratings[CR_EXPERTISE] += scaled; break;
            case ITEM_MOD_ATTACK_POWER:
                acc.ap += scaled;
                acc.rap += scaled;
                break;
            case ITEM_MOD_RANGED_ATTACK_POWER:      acc.rap += scaled; break;
            case ITEM_MOD_MANA_REGENERATION:        acc.mp5 += scaled; break;
            case ITEM_MOD_ARMOR_PENETRATION_RATING: acc.ratings[CR_ARMOR_PENETRATION] += scaled; break;
            case ITEM_MOD_SPELL_POWER:
            case ITEM_MOD_SPELL_HEALING_DONE:
            case ITEM_MOD_SPELL_DAMAGE_DONE:        acc.sp += scaled; break;
            case ITEM_MOD_HEALTH_REGEN:             acc.hp5 += scaled; break;
            case ITEM_MOD_SPELL_PENETRATION:        acc.spPen += scaled; break;
            case ITEM_MOD_BLOCK_VALUE:              acc.bv += scaled; break;
            default: break;
        }
    }

    void AccumulatePassiveSpell(StatAccumulator& acc, SpellInfo const* spellInfo, double pct, double armorPct, double resPct)
    {
        if (!spellInfo)
            return;

        double spellSpMax = 0.0;
        for (uint8 e = 0; e < MAX_SPELL_EFFECTS; ++e)
        {
            SpellEffectInfo const& eff = spellInfo->Effects[e];
            if (eff.Effect != SPELL_EFFECT_APPLY_AURA)
                continue;
            int32 val = eff.CalcValue();
            if (val <= 0)
                continue;
            double scaled = static_cast<double>(val) * pct;
            switch (eff.ApplyAuraName)
            {
                case SPELL_AURA_MOD_ATTACK_POWER:
                    acc.ap += scaled;
                    break;
                case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
                    acc.rap += scaled;
                    break;
                case SPELL_AURA_MOD_DAMAGE_DONE:
                    if ((eff.MiscValue & SPELL_SCHOOL_MASK_MAGIC) == SPELL_SCHOOL_MASK_MAGIC)
                    {
                        spellSpMax = std::max(spellSpMax, scaled);
                    }
                    else
                    {
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_HOLY)   acc.schoolSp[SPELL_SCHOOL_HOLY]   += scaled;
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_FIRE)   acc.schoolSp[SPELL_SCHOOL_FIRE]   += scaled;
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_NATURE) acc.schoolSp[SPELL_SCHOOL_NATURE] += scaled;
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_FROST)  acc.schoolSp[SPELL_SCHOOL_FROST]  += scaled;
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_SHADOW) acc.schoolSp[SPELL_SCHOOL_SHADOW] += scaled;
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_ARCANE) acc.schoolSp[SPELL_SCHOOL_ARCANE] += scaled;
                    }
                    break;
                case SPELL_AURA_MOD_HEALING_DONE:
                    spellSpMax = std::max(spellSpMax, scaled);
                    break;
                case SPELL_AURA_MOD_POWER_REGEN:
                    if (eff.MiscValue == POWER_MANA)
                        acc.mp5 += scaled;
                    break;
                case SPELL_AURA_MOD_REGEN:
                case SPELL_AURA_MOD_HEALTH_REGEN_IN_COMBAT:
                    acc.hp5 += scaled;
                    break;
                case SPELL_AURA_MOD_SHIELD_BLOCKVALUE:
                    acc.bv += scaled;
                    break;
                case SPELL_AURA_MOD_RATING:
                    for (uint32 cr = 0; cr < MAX_COMBAT_RATING; ++cr)
                    {
                        if (eff.MiscValue & (1 << cr))
                            acc.ratings[cr] += scaled;
                    }
                    break;
                case SPELL_AURA_MOD_STAT:
                    if (eff.MiscValue < 0)
                    {
                        acc.str += scaled; acc.agi += scaled; acc.sta += scaled; acc.intel += scaled; acc.spi += scaled;
                    }
                    else
                    {
                        switch (eff.MiscValue)
                        {
                            case STAT_STRENGTH:  acc.str += scaled; break;
                            case STAT_AGILITY:   acc.agi += scaled; break;
                            case STAT_STAMINA:   acc.sta += scaled; break;
                            case STAT_INTELLECT: acc.intel += scaled; break;
                            case STAT_SPIRIT:    acc.spi += scaled; break;
                            default: break;
                        }
                    }
                    break;
                case SPELL_AURA_MOD_RESISTANCE:
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_NORMAL) acc.armor     += static_cast<double>(val) * armorPct;
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_HOLY)   acc.resHoly   += static_cast<double>(val) * resPct;
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_FIRE)   acc.resFire   += static_cast<double>(val) * resPct;
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_NATURE) acc.resNature += static_cast<double>(val) * resPct;
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_FROST)  acc.resFrost  += static_cast<double>(val) * resPct;
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_SHADOW) acc.resShadow += static_cast<double>(val) * resPct;
                    if (eff.MiscValue & SPELL_SCHOOL_MASK_ARCANE) acc.resArcane += static_cast<double>(val) * resPct;
                    break;
                case SPELL_AURA_MOD_INCREASE_HEALTH:
                    acc.health += scaled;
                    break;
                case SPELL_AURA_MOD_INCREASE_ENERGY:
                    if (eff.MiscValue == POWER_MANA)
                        acc.mana += scaled;
                    break;
                default:
                    break;
            }
        }
        acc.sp += spellSpMax;
    }

    void AccumulateEnchantEntry(StatAccumulator& acc, SpellItemEnchantmentEntry const* ench, int32 overrideAmount, double pct, double armorPct, double resPct)
    {
        if (!ench)
            return;

        for (uint32 j = 0; j < MAX_SPELL_ITEM_ENCHANTMENT_EFFECTS; ++j)
        {
            uint32 eType = ench->type[j];
            if (!eType)
                continue;
            int32 amt = (overrideAmount > 0) ? overrideAmount : static_cast<int32>(ench->amount[j]);
            uint32 arg = ench->spellid[j];

            if (eType == ITEM_ENCHANTMENT_TYPE_STAT)
            {
                AccumulateItemStat(acc, arg, amt, pct);
            }
            else if (eType == ITEM_ENCHANTMENT_TYPE_EQUIP_SPELL)
            {
                AccumulatePassiveSpell(acc, sSpellMgr->GetSpellInfo(arg), pct, armorPct, resPct);
            }
            else if (eType == ITEM_ENCHANTMENT_TYPE_RESISTANCE)
            {
                if (amt > 0)
                {
                    switch (arg)
                    {
                        case SPELL_SCHOOL_NORMAL: acc.armor     += static_cast<double>(amt) * armorPct; break;
                        case SPELL_SCHOOL_HOLY:   acc.resHoly   += static_cast<double>(amt) * resPct; break;
                        case SPELL_SCHOOL_FIRE:   acc.resFire   += static_cast<double>(amt) * resPct; break;
                        case SPELL_SCHOOL_NATURE: acc.resNature += static_cast<double>(amt) * resPct; break;
                        case SPELL_SCHOOL_FROST:  acc.resFrost  += static_cast<double>(amt) * resPct; break;
                        case SPELL_SCHOOL_SHADOW: acc.resShadow += static_cast<double>(amt) * resPct; break;
                        case SPELL_SCHOOL_ARCANE: acc.resArcane += static_cast<double>(amt) * resPct; break;
                        default: break;
                    }
                }
            }
        }
    }

    std::string FormatStatAccumulator(StatAccumulator const& acc)
    {
        std::vector<std::string> parts;
        auto add = [&](double val, char const* label)
        {
            if (val <= 0.0001)
                return;
            std::ostringstream ss;
            ss << "+" << std::fixed << std::setprecision(2) << val << " " << label;
            parts.push_back(ss.str());
        };

        add(acc.str, "Str");
        add(acc.agi, "Agi");
        add(acc.sta, "Sta");
        add(acc.intel, "Int");
        add(acc.spi, "Spi");
        add(acc.armor, "Armor");
        add(acc.health, "HP");
        add(acc.mana, "Mana");
        add(acc.ap, "AP");
        add(acc.rap, "RAP");
        add(acc.sp, "SP");
        add(acc.spPen, "SpellPen");
        add(acc.mp5, "MP5");
        add(acc.hp5, "HP5");
        add(acc.bv, "BlockVal");

        add(acc.schoolSp[SPELL_SCHOOL_FIRE],   "Fire SP");
        add(acc.schoolSp[SPELL_SCHOOL_NATURE], "Nature SP");
        add(acc.schoolSp[SPELL_SCHOOL_FROST],  "Frost SP");
        add(acc.schoolSp[SPELL_SCHOOL_SHADOW], "Shadow SP");
        add(acc.schoolSp[SPELL_SCHOOL_ARCANE], "Arcane SP");
        add(acc.schoolSp[SPELL_SCHOOL_HOLY],   "Holy SP");

        auto addTriRating = [&](CombatRating m, CombatRating r, CombatRating s,
                                char const* allLbl, char const* mLbl, char const* rLbl, char const* sLbl)
        {
            double vm = acc.ratings[m], vr = acc.ratings[r], vs = acc.ratings[s];
            if (vm > 0.0001 && std::abs(vm - vr) < 0.0001 && std::abs(vm - vs) < 0.0001)
            {
                add(vm, allLbl);
            }
            else
            {
                add(vm, mLbl);
                add(vr, rLbl);
                add(vs, sLbl);
            }
        };

        addTriRating(CR_CRIT_MELEE, CR_CRIT_RANGED, CR_CRIT_SPELL, "Crit", "Melee Crit", "Ranged Crit", "Spell Crit");
        addTriRating(CR_HIT_MELEE, CR_HIT_RANGED, CR_HIT_SPELL, "Hit", "Melee Hit", "Ranged Hit", "Spell Hit");
        addTriRating(CR_HASTE_MELEE, CR_HASTE_RANGED, CR_HASTE_SPELL, "Haste", "Melee Haste", "Ranged Haste", "Spell Haste");
        addTriRating(CR_CRIT_TAKEN_MELEE, CR_CRIT_TAKEN_RANGED, CR_CRIT_TAKEN_SPELL, "Resil", "Melee Resil", "Ranged Resil", "Spell Resil");

        add(acc.ratings[CR_DEFENSE_SKILL], "Def");
        add(acc.ratings[CR_DODGE], "Dodge");
        add(acc.ratings[CR_PARRY], "Parry");
        add(acc.ratings[CR_BLOCK], "Block");
        add(acc.ratings[CR_EXPERTISE], "Exp");
        add(acc.ratings[CR_ARMOR_PENETRATION], "ArP");

        add(acc.resFire,   "Fire Res");
        add(acc.resNature, "Nature Res");
        add(acc.resFrost,  "Frost Res");
        add(acc.resShadow, "Shadow Res");
        add(acc.resArcane, "Arcane Res");
        add(acc.resHoly,   "Holy Res");

        if (parts.empty())
            return "None";

        std::ostringstream out;
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            if (i > 0)
                out << " | ";
            out << parts[i];
        }
        return out.str();
    }

    bool IsSupportedItemStat(uint32 statType)
    {
        switch (statType)
        {
            case ITEM_MOD_MANA:
            case ITEM_MOD_HEALTH:
            case ITEM_MOD_AGILITY:
            case ITEM_MOD_STRENGTH:
            case ITEM_MOD_INTELLECT:
            case ITEM_MOD_SPIRIT:
            case ITEM_MOD_STAMINA:
            case ITEM_MOD_DEFENSE_SKILL_RATING:
            case ITEM_MOD_DODGE_RATING:
            case ITEM_MOD_PARRY_RATING:
            case ITEM_MOD_BLOCK_RATING:
            case ITEM_MOD_HIT_MELEE_RATING:
            case ITEM_MOD_HIT_RANGED_RATING:
            case ITEM_MOD_HIT_SPELL_RATING:
            case ITEM_MOD_CRIT_MELEE_RATING:
            case ITEM_MOD_CRIT_RANGED_RATING:
            case ITEM_MOD_CRIT_SPELL_RATING:
            case ITEM_MOD_HASTE_MELEE_RATING:
            case ITEM_MOD_HASTE_RANGED_RATING:
            case ITEM_MOD_HASTE_SPELL_RATING:
            case ITEM_MOD_HIT_RATING:
            case ITEM_MOD_CRIT_RATING:
            case ITEM_MOD_RESILIENCE_RATING:
            case ITEM_MOD_HASTE_RATING:
            case ITEM_MOD_EXPERTISE_RATING:
            case ITEM_MOD_ATTACK_POWER:
            case ITEM_MOD_RANGED_ATTACK_POWER:
            case ITEM_MOD_MANA_REGENERATION:
            case ITEM_MOD_ARMOR_PENETRATION_RATING:
            case ITEM_MOD_SPELL_POWER:
            case ITEM_MOD_SPELL_HEALING_DONE:
            case ITEM_MOD_SPELL_DAMAGE_DONE:
            case ITEM_MOD_HEALTH_REGEN:
            case ITEM_MOD_SPELL_PENETRATION:
            case ITEM_MOD_BLOCK_VALUE:
                return true;
            default:
                return false;
        }
    }

    bool HasAttunableStats(ItemTemplate const* proto)
    {
        if (!proto)
            return false;
        if (proto->Armor > 0 || proto->HolyRes > 0 || proto->FireRes > 0 || proto->NatureRes > 0 ||
            proto->FrostRes > 0 || proto->ShadowRes > 0 || proto->ArcaneRes > 0)
            return true;
        if (proto->RandomProperty != 0 || proto->RandomSuffix != 0)
            return true;
        for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
        {
            if (proto->ItemStat[i].ItemStatValue > 0 && IsSupportedItemStat(proto->ItemStat[i].ItemStatType))
                return true;
        }
        for (uint32 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
        {
            if (proto->Spells[s].SpellId <= 0 || proto->Spells[s].SpellTrigger != ITEM_SPELLTRIGGER_ON_EQUIP)
                continue;
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(proto->Spells[s].SpellId);
            if (!spellInfo)
                continue;
            for (uint8 e = 0; e < MAX_SPELL_EFFECTS; ++e)
            {
                SpellEffectInfo const& eff = spellInfo->Effects[e];
                if (eff.Effect != SPELL_EFFECT_APPLY_AURA || !IsPassiveStatAura(eff.ApplyAuraName) || eff.CalcValue() <= 0)
                    continue;
                if (eff.ApplyAuraName == SPELL_AURA_MOD_DAMAGE_DONE &&
                    (eff.MiscValue & (SPELL_SCHOOL_MASK_HOLY | SPELL_SCHOOL_MASK_FIRE | SPELL_SCHOOL_MASK_NATURE |
                                      SPELL_SCHOOL_MASK_FROST | SPELL_SCHOOL_MASK_SHADOW | SPELL_SCHOOL_MASK_ARCANE)) == 0)
                    continue;
                if ((eff.ApplyAuraName == SPELL_AURA_MOD_POWER_REGEN || eff.ApplyAuraName == SPELL_AURA_MOD_INCREASE_ENERGY) &&
                    eff.MiscValue != POWER_MANA)
                    continue;
                return true;
            }
        }
        return false;
    }
}

SimpleAttuneMgr* SimpleAttuneMgr::instance()
{
    static SimpleAttuneMgr mgr;
    return &mgr;
}

void SimpleAttuneMgr::LoadConfig()
{
    _enabled               = sConfigMgr->GetOption<bool>("SimpleAttune.Enable", true);
    _minQuality            = sConfigMgr->GetOption<uint32>("SimpleAttune.MinQuality", ITEM_QUALITY_UNCOMMON);
    _allowWeapons          = sConfigMgr->GetOption<bool>("SimpleAttune.AllowWeapons", false);
    _xpRate                = std::max(0.01f, sConfigMgr->GetOption<float>("SimpleAttune.XPRate", 1.0f));
    _statPct               = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.StatPct", 0.20f)), 0.0, 5.0);
    _resistancePct         = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ResistancePct", 0.20f)), 0.0, 5.0);
    _randomEnchantPct      = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.RandomEnchantPct", 0.10f)), 0.0, 5.0);
    _armorPctCloth         = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Cloth", 0.20f)), 0.0, 5.0);
    _armorPctMisc          = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Misc", 0.20f)), 0.0, 5.0);
    _armorPctLeather       = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Leather", 0.10f)), 0.0, 5.0);
    _armorPctMail          = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Mail", 0.07f)), 0.0, 5.0);
    _armorPctPlate         = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Plate", 0.05f)), 0.0, 5.0);
    _armorPctShield        = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Shield", 0.03f)), 0.0, 5.0);
    _attuneAllQuestRewards = sConfigMgr->GetOption<bool>("SimpleAttune.AttuneAllQuestRewards", true);
    _enforcePrimaryArmor   = sConfigMgr->GetOption<bool>("SimpleAttune.EnforcePrimaryArmor", true);
    _splitXP               = sConfigMgr->GetOption<bool>("SimpleAttune.SplitXP", true);
    _worldKillRange        = std::max(10.0f, sConfigMgr->GetOption<float>("SimpleAttune.WorldKillRange", 100.0f));

    _rankMultNormal        = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.RankMult.Normal", 1.0f)));
    _rankMultRare          = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.RankMult.Rare", 2.0f)));
    _rankMultElite         = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.RankMult.Elite", 2.5f)));
    _rankMultRareElite     = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.RankMult.RareElite", 3.0f)));
    _rankMultBoss          = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.RankMult.Boss", 6.0f)));

    _diffMultDungeon5N     = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Dungeon5N", 1.25f)));
    _diffMultDungeon5H     = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Dungeon5H", 1.75f)));
    _diffMultRaid10N       = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Raid10N", 2.00f)));
    _diffMultRaid15N       = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Raid15N", 2.25f)));
    _diffMultRaid10H       = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Raid10H", 2.50f)));
    _diffMultRaid25N       = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Raid25N", 2.75f)));
    _diffMultRaid25H       = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.DiffMult.Raid25H", 3.50f)));

    _questXPMult           = std::max(0.0, static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.QuestXPMult", 5.0f)));
}

void SimpleAttuneMgr::EnsureDatabaseTable()
{
    CharacterDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `account_item_attune` ("
        "  `account_id` INT UNSIGNED NOT NULL,"
        "  `item_entry` INT UNSIGNED NOT NULL,"
        "  `random_prop_id` INT NOT NULL DEFAULT 0,"
        "  `xp` DOUBLE NOT NULL DEFAULT 0,"
        "  `xp_required` DOUBLE NOT NULL DEFAULT 100,"
        "  `attuned` TINYINT UNSIGNED NOT NULL DEFAULT 0,"
        "  `updated_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,"
        "  PRIMARY KEY (`account_id`, `item_entry`, `random_prop_id`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;"
    );

    QueryResult colCheck = CharacterDatabase.Query("SHOW COLUMNS FROM `account_item_attune` LIKE 'random_prop_id'");
    if (!colCheck)
    {
        LOG_INFO("module", "[SimpleAttune] Migrating account_item_attune schema to v1.3.0+...");
        CharacterDatabase.DirectExecute(
            "ALTER TABLE `account_item_attune` "
            "  ADD COLUMN `random_prop_id` INT NOT NULL DEFAULT 0 AFTER `item_entry`, "
            "  DROP PRIMARY KEY, "
            "  ADD PRIMARY KEY (`account_id`, `item_entry`, `random_prop_id`);"
        );
    }

    CharacterDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `character_attune_repeatable` ("
        "  `guid` INT UNSIGNED NOT NULL,"
        "  `quest_id` INT UNSIGNED NOT NULL,"
        "  PRIMARY KEY (`guid`, `quest_id`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;"
    );

    CharacterDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `character_attune_rate` ("
        "  `guid` INT UNSIGNED NOT NULL,"
        "  `xp_rate` FLOAT NOT NULL DEFAULT 1.0,"
        "  PRIMARY KEY (`guid`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;"
    );
}

void SimpleAttuneMgr::BuildQuestMinLevelCache()
{
    _questItemMinLevel.clear();
    auto record = [this](uint32 itemId, uint32 minLvl)
    {
        if (!itemId || !minLvl)
            return;
        auto it = _questItemMinLevel.find(itemId);
        if (it == _questItemMinLevel.end() || minLvl < it->second)
            _questItemMinLevel[itemId] = minLvl;
    };

    for (auto const& [questId, quest] : sObjectMgr->GetQuestTemplates())
    {
        if (!quest)
            continue;
        uint32 minLvl = quest->GetMinLevel();
        if (!minLvl)
            continue;
        for (uint32 i = 0; i < QUEST_REWARDS_COUNT; ++i)
            record(quest->RewardItemId[i], minLvl);
        for (uint32 i = 0; i < QUEST_REWARD_CHOICES_COUNT; ++i)
            record(quest->RewardChoiceItemId[i], minLvl);
    }

    LOG_INFO("module", "[SimpleAttune] Cached quest minimum levels for {} reward items.", _questItemMinLevel.size());
}

void SimpleAttuneMgr::BuildSchoolSpellDamageCache()
{
    _schoolSpCarrierSpell.fill(0);
    _schoolSpCarrierEffIdx.fill(0);

    // Collect spell IDs already used by live items or enchantments to avoid any aura collision
    std::unordered_set<uint32> usedByItems;
    for (auto const& [entry, tpl] : *sObjectMgr->GetItemTemplateStore())
    {
        for (uint32 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
        {
            if (tpl.Spells[s].SpellId > 0)
                usedByItems.insert(static_cast<uint32>(tpl.Spells[s].SpellId));
        }
    }
    for (uint32 id = 0; id < sSpellItemEnchantmentStore.GetNumRows(); ++id)
    {
        if (SpellItemEnchantmentEntry const* ench = sSpellItemEnchantmentStore.LookupEntry(id))
        {
            for (uint32 j = 0; j < MAX_SPELL_ITEM_ENCHANTMENT_EFFECTS; ++j)
            {
                if (ench->type[j] == ITEM_ENCHANTMENT_TYPE_EQUIP_SPELL && ench->spellid[j] > 0)
                    usedByItems.insert(ench->spellid[j]);
            }
        }
    }

    auto tryPick = [&](bool avoidUsed)
    {
        uint32 maxId = sSpellMgr->GetSpellInfoStoreSize();
        for (uint32 id = 1; id < maxId; ++id)
        {
            if (avoidUsed && usedByItems.count(id))
                continue;
            SpellInfo const* info = sSpellMgr->GetSpellInfo(id);
            if (!info || !info->IsPassive())
                continue;
            if (info->Dispel != DISPEL_NONE || info->Stances != 0 || info->EquippedItemClass != -1)
                continue;
            if (info->Attributes & SPELL_ATTR0_NOT_SHAPESHIFTED)
                continue;

            int matchSchool = -1;
            uint8 matchEff = 0;
            bool clean = true;
            for (uint8 e = 0; e < MAX_SPELL_EFFECTS; ++e)
            {
                SpellEffectInfo const& eff = info->Effects[e];
                if (!eff.Effect)
                    continue;
                if (eff.Effect != SPELL_EFFECT_APPLY_AURA || eff.ApplyAuraName != SPELL_AURA_MOD_DAMAGE_DONE || matchSchool != -1)
                {
                    clean = false;
                    break;
                }
                for (uint32 sch = SPELL_SCHOOL_HOLY; sch < MAX_SPELL_SCHOOL; ++sch)
                {
                    if (eff.MiscValue == (1 << sch))
                    {
                        matchSchool = static_cast<int>(sch);
                        matchEff = e;
                        break;
                    }
                }
                if (matchSchool == -1)
                {
                    clean = false;
                    break;
                }
            }

            if (clean && matchSchool >= SPELL_SCHOOL_HOLY && _schoolSpCarrierSpell[matchSchool] == 0)
            {
                _schoolSpCarrierSpell[matchSchool] = id;
                _schoolSpCarrierEffIdx[matchSchool] = matchEff;
            }
        }
    };

    tryPick(true);  // First pass: prefer unused passive spells (zero collision with gear!)
    tryPick(false); // Fallback pass if any school wasn't filled

    LOG_INFO("module", "[SimpleAttune] School SP carrier spells: Holy={}, Fire={}, Nature={}, Frost={}, Shadow={}, Arcane={}",
        _schoolSpCarrierSpell[SPELL_SCHOOL_HOLY], _schoolSpCarrierSpell[SPELL_SCHOOL_FIRE],
        _schoolSpCarrierSpell[SPELL_SCHOOL_NATURE], _schoolSpCarrierSpell[SPELL_SCHOOL_FROST],
        _schoolSpCarrierSpell[SPELL_SCHOOL_SHADOW], _schoolSpCarrierSpell[SPELL_SCHOOL_ARCANE]);
}

void SimpleAttuneMgr::RemoveSchoolSpAuras(Player* player)
{
    if (!player)
        return;
    for (uint32 sch = SPELL_SCHOOL_HOLY; sch < MAX_SPELL_SCHOOL; ++sch)
    {
        if (_schoolSpCarrierSpell[sch] != 0)
            player->RemoveAura(_schoolSpCarrierSpell[sch]);
    }
}

float SimpleAttuneMgr::GetXPRateForPlayer(Player const* player) const
{
    if (player)
    {
        auto it = _charXPRates.find(player->GetGUID().GetCounter());
        if (it != _charXPRates.end())
            return it->second;
    }
    return _xpRate;
}

bool SimpleAttuneMgr::HasCharacterXPRate(Player const* player) const
{
    if (!player)
        return false;
    return _charXPRates.find(player->GetGUID().GetCounter()) != _charXPRates.end();
}

void SimpleAttuneMgr::SetCharacterXPRate(Player* player, float rate)
{
    if (!player)
        return;
    uint32 guid = player->GetGUID().GetCounter();
    _charXPRates[guid] = rate;
    CharacterDatabase.Execute(
        "INSERT INTO character_attune_rate (guid, xp_rate) VALUES ({}, {:.4f}) "
        "ON DUPLICATE KEY UPDATE xp_rate = VALUES(xp_rate)",
        guid, rate);
}

void SimpleAttuneMgr::ClearCharacterXPRate(Player* player)
{
    if (!player)
        return;
    uint32 guid = player->GetGUID().GetCounter();
    _charXPRates.erase(guid);
    CharacterDatabase.Execute("DELETE FROM character_attune_rate WHERE guid = {}", guid);
}

bool SimpleAttuneMgr::IsRealPlayer(Player const* player) const
{
    if (!player || !player->GetSession())
        return false;
    return !player->GetSession()->IsHeadless();
}

bool SimpleAttuneMgr::IsItemAttunableGlobally(ItemTemplate const* proto) const
{
    if (!proto)
        return false;
    if (proto->Quality < _minQuality)
        return false;
    if (proto->Class == ITEM_CLASS_WEAPON && !_allowWeapons)
        return false;
    if (proto->Class != ITEM_CLASS_ARMOR && proto->Class != ITEM_CLASS_WEAPON)
        return false;

    switch (proto->InventoryType)
    {
        case INVTYPE_NON_EQUIP:
        case INVTYPE_BODY:
        case INVTYPE_BAG:
        case INVTYPE_TABARD:
        case INVTYPE_AMMO:
        case INVTYPE_QUIVER:
            return false;
        default:
            break;
    }

    return HasAttunableStats(proto);
}

uint32 SimpleAttuneMgr::GetEffectiveRequiredLevel(ItemTemplate const* proto) const
{
    if (!proto)
        return 0;
    if (proto->RequiredLevel > 0)
        return proto->RequiredLevel;
    auto it = _questItemMinLevel.find(proto->ItemId);
    if (it != _questItemMinLevel.end())
        return it->second;
    return 0;
}

bool SimpleAttuneMgr::MatchesPrimaryArmorClass(uint8 playerClass, ItemTemplate const* proto) const
{
    if (!_enforcePrimaryArmor || !proto)
        return true;

    if (proto->Class != ITEM_CLASS_ARMOR)
        return true;

    if (proto->InventoryType == INVTYPE_CLOAK)
        return true;

    switch (proto->SubClass)
    {
        case ITEM_SUBCLASS_ARMOR_MISC:
        case ITEM_SUBCLASS_ARMOR_SHIELD:
        case ITEM_SUBCLASS_ARMOR_LIBRAM:
        case ITEM_SUBCLASS_ARMOR_IDOL:
        case ITEM_SUBCLASS_ARMOR_TOTEM:
        case ITEM_SUBCLASS_ARMOR_SIGIL:
            return true;
        default:
            break;
    }

    uint32 reqLvl = GetEffectiveRequiredLevel(proto);
    uint32 tierLvl = reqLvl > 0 ? reqLvl : (proto->ItemLevel >= 45 ? 40 : 1);

    switch (playerClass)
    {
        case CLASS_MAGE:
        case CLASS_PRIEST:
        case CLASS_WARLOCK:
            return proto->SubClass == ITEM_SUBCLASS_ARMOR_CLOTH;
        case CLASS_DRUID:
        case CLASS_ROGUE:
            return proto->SubClass == ITEM_SUBCLASS_ARMOR_LEATHER;
        case CLASS_HUNTER:
        case CLASS_SHAMAN:
            return tierLvl < 40
                ? (proto->SubClass == ITEM_SUBCLASS_ARMOR_LEATHER)
                : (proto->SubClass == ITEM_SUBCLASS_ARMOR_MAIL);
        case CLASS_WARRIOR:
        case CLASS_PALADIN:
            return tierLvl < 40
                ? (proto->SubClass == ITEM_SUBCLASS_ARMOR_MAIL)
                : (proto->SubClass == ITEM_SUBCLASS_ARMOR_PLATE);
        case CLASS_DEATH_KNIGHT:
            return proto->SubClass == ITEM_SUBCLASS_ARMOR_PLATE;
        default:
            return true;
    }
}

bool SimpleAttuneMgr::CanCharacterBenefitFromItem(Player* player, ItemTemplate const* proto) const
{
    if (!player || !proto)
        return false;
    if (!IsItemAttunableGlobally(proto))
        return false;
    if (!MatchesPrimaryArmorClass(player->getClass(), proto))
        return false;

    uint32 reqLvl = GetEffectiveRequiredLevel(proto);
    if (player->GetLevel() < reqLvl)
        return false;

    return player->CanUseItem(proto) == EQUIP_ERR_OK;
}

double SimpleAttuneMgr::CalculateRequiredXP(ItemTemplate const* proto) const
{
    if (!proto)
        return 100.0;
    double ilvl = static_cast<double>(std::max<uint32>(1, proto->ItemLevel));
    double qualMult = 1.0;
    switch (proto->Quality)
    {
        case ITEM_QUALITY_RARE:      qualMult = 1.5; break;
        case ITEM_QUALITY_EPIC:      qualMult = 2.0; break;
        case ITEM_QUALITY_LEGENDARY: qualMult = 3.0; break;
        default:                     qualMult = 1.0; break;
    }
    return std::max(100.0, (200.0 + (ilvl * ilvl * 1.5)) * qualMult);
}

double SimpleAttuneMgr::GetArmorPctForItem(ItemTemplate const* proto) const
{
    if (!proto || proto->Class != ITEM_CLASS_ARMOR)
        return _armorPctMisc;
    switch (proto->SubClass)
    {
        case ITEM_SUBCLASS_ARMOR_CLOTH:   return _armorPctCloth;
        case ITEM_SUBCLASS_ARMOR_LEATHER: return _armorPctLeather;
        case ITEM_SUBCLASS_ARMOR_MAIL:    return _armorPctMail;
        case ITEM_SUBCLASS_ARMOR_PLATE:   return _armorPctPlate;
        case ITEM_SUBCLASS_ARMOR_SHIELD:  return _armorPctShield;
        default:                          return _armorPctMisc;
    }
}

double SimpleAttuneMgr::GetInstanceDifficultyMultiplier(Map const* map) const
{
    if (!map)
        return 1.0;

    if (map->IsRaid())
    {
        if (map->IsHeroic())
            return map->Is25ManRaid() ? _diffMultRaid25H : _diffMultRaid10H;
        InstanceMap const* instMap = map->ToInstanceMap();
        uint32 maxPlayers = instMap ? instMap->GetMaxPlayers() : 0;
        if (map->Is25ManRaid() || maxPlayers >= 25)
            return _diffMultRaid25N;
        if (maxPlayers >= 15)
            return _diffMultRaid15N;
        return _diffMultRaid10N;
    }

    if (map->IsDungeon())
        return map->IsHeroic() ? _diffMultDungeon5H : _diffMultDungeon5N;

    return 1.0;
}

std::string SimpleAttuneMgr::BuildItemLink(ItemTemplate const* proto, int32 randomPropId) const
{
    static char const* qualityColors[] = {
        "ff9d9d9d", "ffffffff", "ff1eff00", "ff0070dd", "ffa335ee", "ffff8000", "ffe6cc80"
    };
    uint32 q = std::min<uint32>(proto->Quality, 6);

    std::string displayName = proto->Name1;
    if (randomPropId > 0)
    {
        if (ItemRandomPropertiesEntry const* prop = sItemRandomPropertiesStore.LookupEntry(static_cast<uint32>(randomPropId)))
        {
            if (prop->Name[0] && prop->Name[0][0] != '\0')
                displayName += std::string(" ") + prop->Name[0];
        }
    }
    else if (randomPropId < 0)
    {
        if (ItemRandomSuffixEntry const* suffix = sItemRandomSuffixStore.LookupEntry(static_cast<uint32>(-randomPropId)))
        {
            if (suffix->Name[0] && suffix->Name[0][0] != '\0')
                displayName += std::string(" ") + suffix->Name[0];
        }
    }

    uint32 suffixFactor = (randomPropId < 0) ? GenerateEnchSuffixFactor(proto->ItemId) : 0;
    std::ostringstream ss;
    ss << "|c" << qualityColors[q] << "|Hitem:" << proto->ItemId << ":0:0:0:0:0:" << randomPropId << ":" << suffixFactor << ":0|h[" << displayName << "]|h|r";
    return ss.str();
}

SimpleAttuneMgr::AccountAttuneMap& SimpleAttuneMgr::GetOrLoadAccount(uint32 accountId)
{
    auto it = _accountData.find(accountId);
    if (it != _accountData.end())
        return it->second;

    auto& map = _accountData[accountId];
    QueryResult res = CharacterDatabase.Query(
        "SELECT item_entry, random_prop_id, xp, xp_required, attuned FROM account_item_attune WHERE account_id = {}", accountId);
    if (res)
    {
        do
        {
            Field* fields = res->Fetch();
            AttuneKey key{ fields[0].Get<uint32>(), fields[1].Get<int32>() };
            AttuneProgress p;
            p.xp = fields[2].Get<double>();
            p.xpRequired = std::max(1.0, fields[3].Get<double>());
            p.attuned = fields[4].Get<uint8>() != 0;
            p.dirty = false;
            map[key] = p;
        } while (res->NextRow());
    }
    return map;
}

void SimpleAttuneMgr::FlushAccount(uint32 accountId)
{
    auto it = _accountData.find(accountId);
    if (it == _accountData.end())
        return;

    for (auto& [key, prog] : it->second)
    {
        if (!prog.dirty)
            continue;
        CharacterDatabase.Execute(
            "INSERT INTO account_item_attune (account_id, item_entry, random_prop_id, xp, xp_required, attuned) "
            "VALUES ({}, {}, {}, {:.4f}, {:.4f}, {}) "
            "ON DUPLICATE KEY UPDATE xp = VALUES(xp), xp_required = VALUES(xp_required), attuned = VALUES(attuned)",
            accountId, key.itemEntry, key.randomPropId, prog.xp, prog.xpRequired, prog.attuned ? 1 : 0);
        prog.dirty = false;
    }
}

void SimpleAttuneMgr::SendAddonPayload(Player* player, std::string const& payload)
{
    if (!IsRealPlayer(player) || payload.empty())
        return;
    WorldPacket data;
    std::string fullMsg = "SATT\t" + payload;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(), fullMsg, CHAT_TAG_NONE);
    player->GetSession()->SendPacket(&data);
}

void SimpleAttuneMgr::SyncSingleToClient(Player* player, AttuneKey const& key, AttuneProgress const& prog)
{
    if (!IsRealPlayer(player))
        return;
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(key.itemEntry);
    uint8 state = 1;
    uint32 pctBps = 0;
    if (prog.attuned)
    {
        state = CanCharacterBenefitFromItem(player, proto) ? 2 : 3;
        pctBps = 10000;
    }
    else
    {
        double ratio = std::clamp(prog.xp / std::max(1.0, prog.xpRequired), 0.0, 0.9999);
        pctBps = static_cast<uint32>(std::floor(ratio * 10000.0));
    }

    std::ostringstream ss;
    ss << "U:" << key.itemEntry << ":" << key.randomPropId << "," << static_cast<uint32>(state) << "," << pctBps;
    SendAddonPayload(player, ss.str());
}

void SimpleAttuneMgr::SyncAllToClient(Player* player)
{
    if (!IsRealPlayer(player))
        return;

    SendAddonPayload(player, "C");

    uint32 accountId = player->GetSession()->GetAccountId();
    auto const& map = GetOrLoadAccount(accountId);

    std::string chunk = "S:";
    bool first = true;
    for (auto const& [key, prog] : map)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(key.itemEntry);
        uint8 state = 1;
        uint32 pctBps = 0;
        if (prog.attuned)
        {
            state = CanCharacterBenefitFromItem(player, proto) ? 2 : 3;
            pctBps = 10000;
        }
        else
        {
            double ratio = std::clamp(prog.xp / std::max(1.0, prog.xpRequired), 0.0, 0.9999);
            pctBps = static_cast<uint32>(std::floor(ratio * 10000.0));
        }

        std::ostringstream part;
        part << key.itemEntry << ":" << key.randomPropId << "," << static_cast<uint32>(state) << "," << pctBps;
        std::string token = part.str();

        if (!first && (chunk.size() + 1 + token.size() > 210))
        {
            SendAddonPayload(player, chunk);
            chunk = "S:";
            first = true;
        }
        if (!first)
            chunk += ';';
        chunk += token;
        first = false;
    }

    if (!first)
        SendAddonPayload(player, chunk);
}

void SimpleAttuneMgr::ApplyStatDelta(Player* player, AttuneStatTotals const& oldT, AttuneStatTotals const& newT)
{
    auto applyFlat = [player](UnitMods mod, UnitModifierFlatType flatType, int32 delta)
    {
        if (delta > 0)
            player->HandleStatFlatModifier(mod, flatType, static_cast<float>(delta), true);
        else if (delta < 0)
            player->HandleStatFlatModifier(mod, flatType, static_cast<float>(-delta), false);
    };

    applyFlat(UNIT_MOD_STAT_STRENGTH,  BASE_VALUE,  newT.strength - oldT.strength);
    applyFlat(UNIT_MOD_STAT_AGILITY,   BASE_VALUE,  newT.agility - oldT.agility);
    applyFlat(UNIT_MOD_STAT_STAMINA,   BASE_VALUE,  newT.stamina - oldT.stamina);
    applyFlat(UNIT_MOD_STAT_INTELLECT, BASE_VALUE,  newT.intellect - oldT.intellect);
    applyFlat(UNIT_MOD_STAT_SPIRIT,    BASE_VALUE,  newT.spirit - oldT.spirit);
    applyFlat(UNIT_MOD_ARMOR,          TOTAL_VALUE, newT.armor - oldT.armor);
    applyFlat(UNIT_MOD_RESISTANCE_HOLY,   TOTAL_VALUE, newT.resHoly   - oldT.resHoly);
    applyFlat(UNIT_MOD_RESISTANCE_FIRE,   TOTAL_VALUE, newT.resFire   - oldT.resFire);
    applyFlat(UNIT_MOD_RESISTANCE_NATURE, TOTAL_VALUE, newT.resNature - oldT.resNature);
    applyFlat(UNIT_MOD_RESISTANCE_FROST,  TOTAL_VALUE, newT.resFrost  - oldT.resFrost);
    applyFlat(UNIT_MOD_RESISTANCE_SHADOW, TOTAL_VALUE, newT.resShadow - oldT.resShadow);
    applyFlat(UNIT_MOD_RESISTANCE_ARCANE, TOTAL_VALUE, newT.resArcane - oldT.resArcane);
    applyFlat(UNIT_MOD_HEALTH,         BASE_VALUE,  newT.health - oldT.health);
    applyFlat(UNIT_MOD_MANA,           BASE_VALUE,  newT.mana - oldT.mana);
    applyFlat(UNIT_MOD_ATTACK_POWER,        TOTAL_VALUE, newT.attackPower - oldT.attackPower);
    applyFlat(UNIT_MOD_ATTACK_POWER_RANGED, TOTAL_VALUE, newT.rangedAttackPower - oldT.rangedAttackPower);

    int32 spDelta = newT.spellPower - oldT.spellPower;
    if (spDelta > 0)      player->ApplySpellPowerBonus(spDelta, true);
    else if (spDelta < 0) player->ApplySpellPowerBonus(-spDelta, false);

    int32 spPenDelta = newT.spellPenetration - oldT.spellPenetration;
    if (spPenDelta > 0)      player->ApplySpellPenetrationBonus(spPenDelta, true);
    else if (spPenDelta < 0) player->ApplySpellPenetrationBonus(-spPenDelta, false);

    for (uint32 sch = SPELL_SCHOOL_HOLY; sch < MAX_SPELL_SCHOOL; ++sch)
    {
        uint32 spellId = _schoolSpCarrierSpell[sch];
        if (!spellId)
            continue;
        int32 val = newT.schoolSp[sch];
        if (val <= 0)
        {
            player->RemoveAura(spellId);
        }
        else
        {
            Aura* aura = player->GetAura(spellId);
            if (!aura)
                aura = player->AddAura(spellId, player);
            if (aura)
            {
                if (AuraEffect* eff = aura->GetEffect(_schoolSpCarrierEffIdx[sch]))
                    eff->ChangeAmount(val);
            }
        }
    }

    int32 mp5Delta = newT.manaRegen - oldT.manaRegen;
    if (mp5Delta > 0)      player->ApplyManaRegenBonus(mp5Delta, true);
    else if (mp5Delta < 0) player->ApplyManaRegenBonus(-mp5Delta, false);

    int32 hp5Delta = newT.healthRegen - oldT.healthRegen;
    if (hp5Delta > 0)      player->ApplyHealthRegenBonus(hp5Delta, true);
    else if (hp5Delta < 0) player->ApplyHealthRegenBonus(-hp5Delta, false);

    int32 bvDelta = newT.blockValue - oldT.blockValue;
    if (bvDelta > 0)      player->HandleBaseModFlatValue(SHIELD_BLOCK_VALUE, static_cast<float>(bvDelta), true);
    else if (bvDelta < 0) player->HandleBaseModFlatValue(SHIELD_BLOCK_VALUE, static_cast<float>(-bvDelta), false);

    for (uint32 cr = 0; cr < MAX_COMBAT_RATING; ++cr)
    {
        int32 d = newT.ratings[cr] - oldT.ratings[cr];
        if (d > 0)      player->ApplyRatingMod(static_cast<CombatRating>(cr), d, true);
        else if (d < 0) player->ApplyRatingMod(static_cast<CombatRating>(cr), -d, false);
    }

    player->UpdateAllStats();
}

void SimpleAttuneMgr::RecalculateAndApply(Player* player)
{
    if (!_enabled || !IsRealPlayer(player))
        return;

    uint32 accountId = player->GetSession()->GetAccountId();
    auto const& map = GetOrLoadAccount(accountId);

    StatAccumulator acc;
    std::unordered_set<uint32> baseItemsCounted;

    for (auto const& [key, prog] : map)
    {
        if (!prog.attuned)
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(key.itemEntry);
        if (!CanCharacterBenefitFromItem(player, proto))
            continue;

        double armorPct = GetArmorPctForItem(proto);

        if (baseItemsCounted.insert(key.itemEntry).second)
        {
            if (proto->Armor > 0)     acc.armor     += static_cast<double>(proto->Armor) * armorPct;
            if (proto->HolyRes > 0)   acc.resHoly   += static_cast<double>(proto->HolyRes) * _resistancePct;
            if (proto->FireRes > 0)   acc.resFire   += static_cast<double>(proto->FireRes) * _resistancePct;
            if (proto->NatureRes > 0) acc.resNature += static_cast<double>(proto->NatureRes) * _resistancePct;
            if (proto->FrostRes > 0)  acc.resFrost  += static_cast<double>(proto->FrostRes) * _resistancePct;
            if (proto->ShadowRes > 0) acc.resShadow += static_cast<double>(proto->ShadowRes) * _resistancePct;
            if (proto->ArcaneRes > 0) acc.resArcane += static_cast<double>(proto->ArcaneRes) * _resistancePct;

            for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
                AccumulateItemStat(acc, proto->ItemStat[i].ItemStatType, proto->ItemStat[i].ItemStatValue, _statPct);

            for (uint32 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
            {
                if (proto->Spells[s].SpellId <= 0 || proto->Spells[s].SpellTrigger != ITEM_SPELLTRIGGER_ON_EQUIP)
                    continue;
                AccumulatePassiveSpell(acc, sSpellMgr->GetSpellInfo(proto->Spells[s].SpellId), _statPct, armorPct, _resistancePct);
            }
        }

        double randArmorPct = std::min(armorPct, _randomEnchantPct);
        if (key.randomPropId > 0)
        {
            if (ItemRandomPropertiesEntry const* prop = sItemRandomPropertiesStore.LookupEntry(static_cast<uint32>(key.randomPropId)))
            {
                for (uint32 enchId : prop->Enchantment)
                {
                    if (!enchId)
                        continue;
                    AccumulateEnchantEntry(acc, sSpellItemEnchantmentStore.LookupEntry(enchId), 0, _randomEnchantPct, randArmorPct, _randomEnchantPct);
                }
            }
        }
        else if (key.randomPropId < 0)
        {
            if (ItemRandomSuffixEntry const* suffix = sItemRandomSuffixStore.LookupEntry(static_cast<uint32>(-key.randomPropId)))
            {
                uint32 factor = GenerateEnchSuffixFactor(proto->ItemId);
                for (std::size_t k = 0; k < suffix->Enchantment.size(); ++k)
                {
                    uint32 enchId = suffix->Enchantment[k];
                    uint32 allocPct = suffix->AllocationPct[k];
                    if (!enchId || !allocPct)
                        continue;
                    int32 val = static_cast<int32>((allocPct * factor) / 10000);
                    AccumulateEnchantEntry(acc, sSpellItemEnchantmentStore.LookupEntry(enchId), val, _randomEnchantPct, randArmorPct, _randomEnchantPct);
                }
            }
        }
    }

    AttuneStatTotals newTotals;
    newTotals.strength          = static_cast<int32>(std::floor(acc.str));
    newTotals.agility           = static_cast<int32>(std::floor(acc.agi));
    newTotals.stamina           = static_cast<int32>(std::floor(acc.sta));
    newTotals.intellect         = static_cast<int32>(std::floor(acc.intel));
    newTotals.spirit            = static_cast<int32>(std::floor(acc.spi));
    newTotals.armor             = static_cast<int32>(std::floor(acc.armor));
    newTotals.health            = static_cast<int32>(std::floor(acc.health));
    newTotals.mana              = static_cast<int32>(std::floor(acc.mana));
    newTotals.attackPower       = static_cast<int32>(std::floor(acc.ap));
    newTotals.rangedAttackPower = static_cast<int32>(std::floor(acc.rap));
    newTotals.spellPower        = static_cast<int32>(std::floor(acc.sp));
    newTotals.spellPenetration  = static_cast<int32>(std::floor(acc.spPen));
    for (uint32 sch = SPELL_SCHOOL_HOLY; sch < MAX_SPELL_SCHOOL; ++sch)
        newTotals.schoolSp[sch] = static_cast<int32>(std::floor(acc.schoolSp[sch]));
    newTotals.manaRegen         = static_cast<int32>(std::floor(acc.mp5));
    newTotals.healthRegen       = static_cast<int32>(std::floor(acc.hp5));
    newTotals.blockValue        = static_cast<int32>(std::floor(acc.bv));
    newTotals.resHoly           = static_cast<int32>(std::floor(acc.resHoly));
    newTotals.resFire           = static_cast<int32>(std::floor(acc.resFire));
    newTotals.resNature         = static_cast<int32>(std::floor(acc.resNature));
    newTotals.resFrost          = static_cast<int32>(std::floor(acc.resFrost));
    newTotals.resShadow         = static_cast<int32>(std::floor(acc.resShadow));
    newTotals.resArcane         = static_cast<int32>(std::floor(acc.resArcane));
    for (uint32 cr = 0; cr < MAX_COMBAT_RATING; ++cr)
        newTotals.ratings[cr] = static_cast<int32>(std::floor(acc.ratings[cr]));

    AttuneStatTotals& oldTotals = _appliedStats[player->GetGUID()];
    ApplyStatDelta(player, oldTotals, newTotals);
    oldTotals = newTotals;
}

void SimpleAttuneMgr::AwardEquippedAttuneXP(Player* player, double xpGain)
{
    if (!_enabled || !IsRealPlayer(player) || xpGain <= 0.0)
        return;

    uint32 accountId = player->GetSession()->GetAccountId();
    auto& map = GetOrLoadAccount(accountId);

    struct AttuneTarget
    {
        Item* item;
        ItemTemplate const* proto;
        AttuneKey key;
    };

    std::vector<AttuneTarget> targets;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item)
            continue;
        ItemTemplate const* proto = item->GetTemplate();
        if (!IsItemAttunableGlobally(proto))
            continue;
        if (!MatchesPrimaryArmorClass(player->getClass(), proto))
            continue;

        AttuneKey key{ proto->ItemId, item->GetItemRandomPropertyId() };
        auto it = map.find(key);
        if (it != map.end() && it->second.attuned)
            continue;

        targets.push_back({ item, proto, key });
    }

    if (targets.empty())
        return;

    double perItemXp = _splitXP ? (xpGain / static_cast<double>(targets.size())) : xpGain;
    bool anyNewlyAttuned = false;

    for (auto const& target : targets)
    {
        auto& prog = map[target.key];
        if (prog.attuned)
            continue;

        if (prog.xpRequired <= 1.0 || prog.xp == 0.0)
            prog.xpRequired = CalculateRequiredXP(target.proto);

        prog.xp += perItemXp;
        prog.dirty = true;

        if (prog.xp >= prog.xpRequired)
        {
            prog.xp = prog.xpRequired;
            prog.attuned = true;
            anyNewlyAttuned = true;

            // Close dungeon BoP trade & vendor refund windows upon first-time attunement
            target.item->SetBinding(true);
            if (target.item->IsBOPTradable())
                target.item->ClearSoulboundTradeable(player);
            if (target.item->IsRefundable())
                target.item->SetNotRefundable(player);

            if (target.key.randomPropId != 0)
            {
                ChatHandler(player->GetSession()).PSendSysMessage(
                    "|cff00ff88[SimpleAttune]|r {} attuned! (base stats once + {}% random enchant absorbed)",
                    BuildItemLink(target.proto, target.key.randomPropId), static_cast<int32>(std::round(_randomEnchantPct * 100.0)));
            }
            else
            {
                ChatHandler(player->GetSession()).PSendSysMessage(
                    "|cff00ff88[SimpleAttune]|r {} attuned! ({}% stats permanently absorbed)",
                    BuildItemLink(target.proto, 0), static_cast<int32>(std::round(_statPct * 100.0)));
            }
        }

        SyncSingleToClient(player, target.key, prog);
    }

    if (anyNewlyAttuned)
    {
        FlushAccount(accountId);
        RecalculateAndApply(player);
    }
}

void SimpleAttuneMgr::OnLogin(Player* player)
{
    if (!_enabled || !IsRealPlayer(player))
        return;
    uint32 guid = player->GetGUID().GetCounter();
    _charXPRates.erase(guid);
    if (QueryResult res = CharacterDatabase.Query("SELECT xp_rate FROM character_attune_rate WHERE guid = {}", guid))
        _charXPRates[guid] = std::clamp(res->Fetch()[0].Get<float>(), 0.01f, 1000.0f);

    _appliedStats.erase(player->GetGUID());
    RecalculateAndApply(player);
    SyncAllToClient(player);
}

void SimpleAttuneMgr::OnLogout(Player* player)
{
    if (!IsRealPlayer(player))
        return;
    FlushAccount(player->GetSession()->GetAccountId());
    RemoveSchoolSpAuras(player);
    _appliedStats.erase(player->GetGUID());
    _charXPRates.erase(player->GetGUID().GetCounter());
}

void SimpleAttuneMgr::OnLevelChanged(Player* player)
{
    if (!_enabled || !IsRealPlayer(player))
        return;
    RecalculateAndApply(player);
    SyncAllToClient(player);
}

void SimpleAttuneMgr::OnUnitDeath(Unit* unit, Unit* killer)
{
    if (!_enabled || !unit || !killer)
        return;

    Map* map = unit->GetMap();
    if (!map)
        return;

    bool isPvpKill = unit->IsPlayer();
    Creature* killedCreature = unit->ToCreature();

    if (!isPvpKill)
    {
        if (!killedCreature)
            return;
        if (killedCreature->IsCritter() || killedCreature->IsTotem() || killedCreature->IsPet() || killedCreature->IsGuardian())
            return;
        if (CreatureTemplate const* cInfo = killedCreature->GetCreatureTemplate())
        {
            if (cInfo->flags_extra & CREATURE_FLAG_EXTRA_NO_XP)
                return;
        }
    }

    std::unordered_set<Player*> recipients;
    bool inPveInstance = map->IsDungeon() || map->IsRaid();

    auto considerPlayer = [&](Player* candidate)
    {
        if (!IsRealPlayer(candidate) || candidate == unit)
            return;
        if (candidate->GetMap() != map)
            return;
        if (isPvpKill && candidate->IsFriendlyTo(unit))
            return;
        if (!inPveInstance && !candidate->IsWithinDistInMap(unit, _worldKillRange))
            return;
        recipients.insert(candidate);
    };

    auto considerGroup = [&](Group* grp)
    {
        if (!grp)
            return;
        for (GroupReference* itr = grp->GetFirstMember(); itr != nullptr; itr = itr->next())
            considerPlayer(itr->GetSource());
    };

    if (Player* killerPlayer = killer->GetCharmerOrOwnerPlayerOrPlayerItself())
    {
        if (Group* grp = killerPlayer->GetGroup())
            considerGroup(grp);
        else
            considerPlayer(killerPlayer);
    }

    if (killedCreature)
    {
        if (Group* lootGrp = killedCreature->GetLootRecipientGroup())
            considerGroup(lootGrp);
        else if (Player* lootPlayer = killedCreature->GetLootRecipient())
            considerPlayer(lootPlayer);
    }

    if (recipients.empty())
        return;

    uint32 victimLvl = std::max<uint32>(1, unit->GetLevel());
    double rankMult = _rankMultNormal;
    double diffMult = 1.0;

    if (isPvpKill)
    {
        rankMult = _rankMultElite;
        diffMult = 1.0;
    }
    else
    {
        diffMult = GetInstanceDifficultyMultiplier(map);
        CreatureTemplate const* cInfo = killedCreature->GetCreatureTemplate();
        if (killedCreature->IsDungeonBoss() || (cInfo && cInfo->rank == CREATURE_ELITE_WORLDBOSS))
            rankMult = _rankMultBoss;
        else if (cInfo)
        {
            switch (cInfo->rank)
            {
                case CREATURE_ELITE_ELITE:     rankMult = _rankMultElite; break;
                case CREATURE_ELITE_RAREELITE: rankMult = _rankMultRareElite; break;
                case CREATURE_ELITE_RARE:      rankMult = _rankMultRare; break;
                default:                       rankMult = _rankMultNormal; break;
            }
        }
    }

    double baseXpGain = (45.0 + static_cast<double>(victimLvl) * static_cast<double>(victimLvl) * 0.18)
        * rankMult * diffMult;

    for (Player* recipient : recipients)
        AwardEquippedAttuneXP(recipient, baseXpGain * static_cast<double>(GetXPRateForPlayer(recipient)));
}

void SimpleAttuneMgr::OnCompleteQuest(Player* player, Quest const* quest)
{
    if (!_enabled || !IsRealPlayer(player) || !quest)
        return;

    // 1. Grant full Quest Attune XP to equipped gear (player-level independent!)
    if (_questXPMult > 0.0)
    {
        bool grantQuestXp = true;
        if (quest->IsRepeatable() && !quest->IsDailyOrWeekly())
        {
            uint32 charGuid = player->GetGUID().GetCounter();
            uint32 questId = quest->GetQuestId();
            QueryResult res = CharacterDatabase.Query(
                "SELECT 1 FROM character_attune_repeatable WHERE guid = {} AND quest_id = {}", charGuid, questId);
            if (res)
            {
                grantQuestXp = false;
            }
            else
            {
                CharacterDatabase.Execute(
                    "INSERT IGNORE INTO character_attune_repeatable (guid, quest_id) VALUES ({}, {})", charGuid, questId);
            }
        }

        if (grantQuestXp)
        {
            int32 rawLvl = quest->GetQuestLevel();
            uint32 qLvl = rawLvl > 0
                ? static_cast<uint32>(rawLvl)
                : (quest->GetMinLevel() > 0 ? quest->GetMinLevel() : std::max<uint32>(1, player->GetLevel()));

            double typeMult = 1.0;
            switch (quest->GetType())
            {
                case 1:  // Group / Elite
                case 81: // Dungeon
                case 85: // Heroic
                    typeMult = 1.5;
                    break;
                case 62: // Raid
                case 88: // Raid (10)
                case 89: // Raid (25)
                    typeMult = 2.0;
                    break;
                default:
                    break;
            }

            double questXp = (45.0 + static_cast<double>(qLvl) * static_cast<double>(qLvl) * 0.18)
                * _questXPMult * typeMult * static_cast<double>(GetXPRateForPlayer(player));
            AwardEquippedAttuneXP(player, questXp);
        }
    }

    // 2. Auto-attune all eligible non-weapon quest rewards (including unchosen choices)
    if (!_attuneAllQuestRewards)
        return;

    uint32 accountId = player->GetSession()->GetAccountId();
    auto& map = GetOrLoadAccount(accountId);
    bool anyNewlyAttuned = false;

    auto processReward = [&](uint32 itemId)
    {
        if (!itemId)
            return;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!IsItemAttunableGlobally(proto))
            return;

        AttuneKey key{ itemId, 0 };
        auto& prog = map[key];
        if (prog.attuned)
            return;

        prog.xpRequired = CalculateRequiredXP(proto);
        prog.xp = prog.xpRequired;
        prog.attuned = true;
        prog.dirty = true;
        anyNewlyAttuned = true;

        bool activeNow = CanCharacterBenefitFromItem(player, proto);
        if (activeNow)
        {
            ChatHandler(player->GetSession()).PSendSysMessage(
                "|cff00ff88[SimpleAttune]|r Quest reward attuned: {}", BuildItemLink(proto, 0));
        }
        else
        {
            ChatHandler(player->GetSession()).PSendSysMessage(
                "|cffffaa00[SimpleAttune]|r Quest reward attuned for account (inactive): {}", BuildItemLink(proto, 0));
        }

        SyncSingleToClient(player, key, prog);
    };

    for (uint32 i = 0; i < QUEST_REWARDS_COUNT; ++i)
        processReward(quest->RewardItemId[i]);
    for (uint32 i = 0; i < QUEST_REWARD_CHOICES_COUNT; ++i)
        processReward(quest->RewardChoiceItemId[i]);

    if (anyNewlyAttuned)
    {
        FlushAccount(accountId);
        RecalculateAndApply(player);
    }
}

void SimpleAttuneMgr::PrintStatsSummary(ChatHandler* handler, Player* player)
{
    uint32 accountId = player->GetSession()->GetAccountId();
    auto const& map = GetOrLoadAccount(accountId);
    uint32 totalAttuned = 0;
    uint32 activeAttuned = 0;
    std::unordered_set<uint32> uniqueActiveBases;
    for (auto const& [key, prog] : map)
    {
        if (!prog.attuned)
            continue;
        ++totalAttuned;
        if (CanCharacterBenefitFromItem(player, sObjectMgr->GetItemTemplate(key.itemEntry)))
        {
            ++activeAttuned;
            uniqueActiveBases.insert(key.itemEntry);
        }
    }

    auto const& t = _appliedStats[player->GetGUID()];
    handler->PSendSysMessage("|cff00ff88=== SimpleAttune Summary ===|r");
    handler->PSendSysMessage("Items Attuned: |cff00ff00{} active ({} unique bases)|r / {} total | XP Rate: |cffffff00{:.2f}x{}|r",
        activeAttuned, uniqueActiveBases.size(), totalAttuned, GetXPRateForPlayer(player),
        HasCharacterXPRate(player) ? " (override)" : "");
    handler->PSendSysMessage("Primary: +{} Str | +{} Agi | +{} Sta | +{} Int | +{} Spi | +{} Armor | +{} HP | +{} Mana",
        t.strength, t.agility, t.stamina, t.intellect, t.spirit, t.armor, t.health, t.mana);
    handler->PSendSysMessage("Power/Regen: +{} AP | +{} RAP | +{} SP | +{} SpellPen | +{} MP5 | +{} HP5 | +{} BlockVal",
        t.attackPower, t.rangedAttackPower, t.spellPower, t.spellPenetration, t.manaRegen, t.healthRegen, t.blockValue);
    handler->PSendSysMessage("School SP: +{} Fire | +{} Nature | +{} Frost | +{} Shadow | +{} Arcane | +{} Holy",
        t.schoolSp[SPELL_SCHOOL_FIRE], t.schoolSp[SPELL_SCHOOL_NATURE], t.schoolSp[SPELL_SCHOOL_FROST],
        t.schoolSp[SPELL_SCHOOL_SHADOW], t.schoolSp[SPELL_SCHOOL_ARCANE], t.schoolSp[SPELL_SCHOOL_HOLY]);
    handler->PSendSysMessage("Ratings: +{} Crit(M/R/S:{}/{}/{}) | +{} Hit(M/R/S:{}/{}/{}) | +{} Haste(M/R/S:{}/{}/{})",
        t.ratings[CR_CRIT_MELEE], t.ratings[CR_CRIT_MELEE], t.ratings[CR_CRIT_RANGED], t.ratings[CR_CRIT_SPELL],
        t.ratings[CR_HIT_MELEE], t.ratings[CR_HIT_MELEE], t.ratings[CR_HIT_RANGED], t.ratings[CR_HIT_SPELL],
        t.ratings[CR_HASTE_MELEE], t.ratings[CR_HASTE_MELEE], t.ratings[CR_HASTE_RANGED], t.ratings[CR_HASTE_SPELL]);
    handler->PSendSysMessage("Defense: +{} Def | +{} Dodge | +{} Parry | +{} Block | +{} Exp | +{} ArP | +{} Resil",
        t.ratings[CR_DEFENSE_SKILL], t.ratings[CR_DODGE], t.ratings[CR_PARRY], t.ratings[CR_BLOCK],
        t.ratings[CR_EXPERTISE], t.ratings[CR_ARMOR_PENETRATION], t.ratings[CR_CRIT_TAKEN_MELEE]);
    handler->PSendSysMessage("Resistances: +{} Fire | +{} Nature | +{} Frost | +{} Shadow | +{} Arcane | +{} Holy",
        t.resFire, t.resNature, t.resFrost, t.resShadow, t.resArcane, t.resHoly);
}

void SimpleAttuneMgr::PrintEquippedProgress(ChatHandler* handler, Player* player)
{
    uint32 accountId = player->GetSession()->GetAccountId();
    auto const& map = GetOrLoadAccount(accountId);
    handler->PSendSysMessage("|cff00ff88=== Equipped Attunement Progress ===|r");
    bool any = false;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item)
            continue;
        ItemTemplate const* proto = item->GetTemplate();
        if (!IsItemAttunableGlobally(proto) || !MatchesPrimaryArmorClass(player->getClass(), proto))
            continue;
        any = true;
        AttuneKey key{ proto->ItemId, item->GetItemRandomPropertyId() };
        auto it = map.find(key);
        if (it == map.end())
            handler->PSendSysMessage("  {} : 0.00%", BuildItemLink(proto, key.randomPropId));
        else if (it->second.attuned)
            handler->PSendSysMessage("  {} : |cff00ff00Attuned (active)|r", BuildItemLink(proto, key.randomPropId));
        else
        {
            double pct = std::clamp(it->second.xp / std::max(1.0, it->second.xpRequired) * 100.0, 0.0, 99.99);
            handler->PSendSysMessage("  {} : |cffffff00{:.2f}%|r", BuildItemLink(proto, key.randomPropId), pct);
        }
    }
    if (!any)
        handler->SendSysMessage("No attunable Green+ armor/jewelry equipped.");
}

void SimpleAttuneMgr::PrintItemCheck(ChatHandler* handler, Player* player, uint32 itemId, int32 randomPropId)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    if (!proto)
    {
        handler->PSendSysMessage("|cffff4444[SimpleAttune]|r Unknown item ID: {}", itemId);
        return;
    }

    if (randomPropId != 0)
        handler->PSendSysMessage("|cff00ff88=== SimpleAttune Check:|r {} |cffaaaaaa(ID: {}, RandProp: {})|r |cff00ff88===|r",
            BuildItemLink(proto, randomPropId), itemId, randomPropId);
    else
        handler->PSendSysMessage("|cff00ff88=== SimpleAttune Check:|r {} |cffaaaaaa(ID: {})|r |cff00ff88===|r",
            BuildItemLink(proto, 0), itemId);

    // 1. Global attunability check with exact reason
    if (proto->Quality < _minQuality)
    {
        handler->SendSysMessage("Status: |cff999999Not Attunable (item quality below minimum threshold)|r");
        return;
    }
    if (proto->Class == ITEM_CLASS_WEAPON && !_allowWeapons)
    {
        handler->SendSysMessage("Status: |cff999999Not Attunable (weapons are disabled)|r");
        return;
    }
    if (proto->Class != ITEM_CLASS_ARMOR && proto->Class != ITEM_CLASS_WEAPON)
    {
        handler->SendSysMessage("Status: |cff999999Not Attunable (non-equippable item class)|r");
        return;
    }
    switch (proto->InventoryType)
    {
        case INVTYPE_NON_EQUIP:
        case INVTYPE_BODY:
        case INVTYPE_BAG:
        case INVTYPE_TABARD:
        case INVTYPE_AMMO:
        case INVTYPE_QUIVER:
            handler->SendSysMessage("Status: |cff999999Not Attunable (slot not eligible)|r");
            return;
        default:
            break;
    }
    if (!HasAttunableStats(proto))
    {
        handler->SendSysMessage("Status: |cff999999No Attunable Stats|r");
        return;
    }

    // 2. Account status & character usability reason
    uint32 accountId = player->GetSession()->GetAccountId();
    auto const& map = GetOrLoadAccount(accountId);
    AttuneKey key{ itemId, randomPropId };
    auto it = map.find(key);

    uint32 otherVariants = 0;
    bool baseAlreadyAttuned = false;
    for (auto const& [k, p] : map)
    {
        if (k.itemEntry == itemId && p.attuned)
        {
            baseAlreadyAttuned = true;
            if (k.randomPropId != randomPropId)
                ++otherVariants;
        }
    }

    std::string inactiveReason;
    uint32 reqLvl = GetEffectiveRequiredLevel(proto);
    if (!MatchesPrimaryArmorClass(player->getClass(), proto))
        inactiveReason = "primary armor class mismatch";
    else if (player->GetLevel() < reqLvl)
        inactiveReason = "requires Level " + std::to_string(reqLvl);
    else if (player->CanUseItem(proto) != EQUIP_ERR_OK)
        inactiveReason = "class/race/skill restriction";

    double reqXp = CalculateRequiredXP(proto);
    if (it != map.end() && it->second.attuned)
    {
        if (inactiveReason.empty())
            handler->SendSysMessage("Status: |cff00ff00Attuned (active)|r");
        else
            handler->PSendSysMessage("Status: |cffffaa00Attuned (inactive - {})|r", inactiveReason);
    }
    else if (randomPropId == 0 && baseAlreadyAttuned)
    {
        if (inactiveReason.empty())
            handler->PSendSysMessage("Status: |cff00ff00Base Attuned (active - via {} random-enchant variant(s))|r", otherVariants);
        else
            handler->PSendSysMessage("Status: |cffffaa00Base Attuned (inactive - {}, via {} random-enchant variant(s))|r", inactiveReason, otherVariants);
    }
    else if (it != map.end() && it->second.xp > 0.0)
    {
        double xpReq = std::max(1.0, it->second.xpRequired);
        double pct = std::clamp((it->second.xp / xpReq) * 100.0, 0.0, 99.99);
        if (inactiveReason.empty())
            handler->PSendSysMessage("Status: |cffffff00Attuned XP: {:.2f}% ({:.0f} / {:.0f} XP)|r", pct, it->second.xp, xpReq);
        else
            handler->PSendSysMessage("Status: |cff99aaccIn progress on account ({:.2f}%) - cannot attune here ({})|r", pct, inactiveReason);
    }
    else
    {
        if (inactiveReason.empty())
            handler->PSendSysMessage("Status: Not Attuned (0.00% - requires {:.0f} XP)", reqXp);
        else
            handler->PSendSysMessage("Status: |cff99aaccNot Attuned ({} - requires {:.0f} XP)|r", inactiveReason, reqXp);
    }

    // 3. Exact 2-decimal stat breakdown using the live accumulation helpers
    double armorPct = GetArmorPctForItem(proto);
    StatAccumulator baseAcc;
    if (proto->Armor > 0)     baseAcc.armor     += static_cast<double>(proto->Armor) * armorPct;
    if (proto->HolyRes > 0)   baseAcc.resHoly   += static_cast<double>(proto->HolyRes) * _resistancePct;
    if (proto->FireRes > 0)   baseAcc.resFire   += static_cast<double>(proto->FireRes) * _resistancePct;
    if (proto->NatureRes > 0) baseAcc.resNature += static_cast<double>(proto->NatureRes) * _resistancePct;
    if (proto->FrostRes > 0)  baseAcc.resFrost  += static_cast<double>(proto->FrostRes) * _resistancePct;
    if (proto->ShadowRes > 0) baseAcc.resShadow += static_cast<double>(proto->ShadowRes) * _resistancePct;
    if (proto->ArcaneRes > 0) baseAcc.resArcane += static_cast<double>(proto->ArcaneRes) * _resistancePct;

    for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
        AccumulateItemStat(baseAcc, proto->ItemStat[i].ItemStatType, proto->ItemStat[i].ItemStatValue, _statPct);

    for (uint32 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
    {
        if (proto->Spells[s].SpellId <= 0 || proto->Spells[s].SpellTrigger != ITEM_SPELLTRIGGER_ON_EQUIP)
            continue;
        AccumulatePassiveSpell(baseAcc, sSpellMgr->GetSpellInfo(proto->Spells[s].SpellId), _statPct, armorPct, _resistancePct);
    }

    if (randomPropId == 0)
    {
        handler->PSendSysMessage("Absorbed Stats: |cff00ddff{}|r", FormatStatAccumulator(baseAcc));
        if (otherVariants > 0 && it != map.end() && it->second.attuned)
            handler->PSendSysMessage("|cffaaaaaaNote: {} attuned random-enchant variant(s) of this base item also exist on your account.|r", otherVariants);
    }
    else
    {
        StatAccumulator randAcc;
        double randArmorPct = std::min(armorPct, _randomEnchantPct);
        if (randomPropId > 0)
        {
            if (ItemRandomPropertiesEntry const* prop = sItemRandomPropertiesStore.LookupEntry(static_cast<uint32>(randomPropId)))
            {
                for (uint32 enchId : prop->Enchantment)
                {
                    if (enchId)
                        AccumulateEnchantEntry(randAcc, sSpellItemEnchantmentStore.LookupEntry(enchId), 0, _randomEnchantPct, randArmorPct, _randomEnchantPct);
                }
            }
        }
        else
        {
            if (ItemRandomSuffixEntry const* suffix = sItemRandomSuffixStore.LookupEntry(static_cast<uint32>(-randomPropId)))
            {
                uint32 factor = GenerateEnchSuffixFactor(proto->ItemId);
                for (std::size_t k = 0; k < suffix->Enchantment.size(); ++k)
                {
                    uint32 enchId = suffix->Enchantment[k];
                    uint32 allocPct = suffix->AllocationPct[k];
                    if (!enchId || !allocPct)
                        continue;
                    int32 val = static_cast<int32>((allocPct * factor) / 10000);
                    AccumulateEnchantEntry(randAcc, sSpellItemEnchantmentStore.LookupEntry(enchId), val, _randomEnchantPct, randArmorPct, _randomEnchantPct);
                }
            }
        }

        handler->PSendSysMessage("Base Stats (once per base): |cff00ddff{}|r", FormatStatAccumulator(baseAcc));
        handler->PSendSysMessage("Random Enchant ({}%): |cffcc99ff{}|r",
            static_cast<int32>(std::round(_randomEnchantPct * 100.0)), FormatStatAccumulator(randAcc));
        if (baseAlreadyAttuned && (it == map.end() || !it->second.attuned))
            handler->SendSysMessage("|cffaaaaaaNote: Base stats are already absorbed from another attuned variant; attuning this adds the Random Enchant only.|r");
    }
}

// --- SCRIPTS ---

class SimpleAttuneWorldScript : public WorldScript
{
public:
    SimpleAttuneWorldScript() : WorldScript("SimpleAttuneWorldScript") { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        sSimpleAttune->LoadConfig();
    }

    void OnStartup() override
    {
        sSimpleAttune->EnsureDatabaseTable();
        sSimpleAttune->BuildQuestMinLevelCache();
        sSimpleAttune->BuildSchoolSpellDamageCache();
        LOG_INFO("module", "[SimpleAttune] Loaded v1.7.1 (enabled={}, xpRate={:.2f}x)",
            sSimpleAttune->IsEnabled(), sSimpleAttune->GetXPRate());
    }
};

class SimpleAttuneUnitScript : public UnitScript
{
public:
    SimpleAttuneUnitScript() : UnitScript("SimpleAttuneUnitScript") { }

    void OnUnitDeath(Unit* unit, Unit* killer) override
    {
        sSimpleAttune->OnUnitDeath(unit, killer);
    }
};

class SimpleAttunePlayerScript : public PlayerScript
{
public:
    SimpleAttunePlayerScript() : PlayerScript("SimpleAttunePlayerScript") { }

    void OnPlayerLogin(Player* player) override
    {
        sSimpleAttune->OnLogin(player);
    }

    void OnPlayerLogout(Player* player) override
    {
        sSimpleAttune->OnLogout(player);
    }

    void OnPlayerLevelChanged(Player* player, uint8 /*oldlevel*/) override
    {
        sSimpleAttune->OnLevelChanged(player);
    }

    void OnPlayerCompleteQuest(Player* player, Quest const* quest) override
    {
        sSimpleAttune->OnCompleteQuest(player, quest);
    }
};

class SimpleAttuneCommandScript : public CommandScript
{
public:
    SimpleAttuneCommandScript() : CommandScript("SimpleAttuneCommandScript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable attuneSubCommands =
        {
            { "stats", HandleStatsCommand, SEC_PLAYER,     Console::No },
            { "list",  HandleListCommand,  SEC_PLAYER,     Console::No },
            { "check", HandleCheckCommand, SEC_PLAYER,     Console::No },
            { "sync",  HandleSyncCommand,  SEC_PLAYER,     Console::No },
            { "rate",  HandleRateCommand,  SEC_GAMEMASTER, Console::No },
            { "",      HandleStatsCommand, SEC_PLAYER,     Console::No },
        };
        static ChatCommandTable commandTable =
        {
            { "attune", attuneSubCommands },
        };
        return commandTable;
    }

    static bool HandleStatsCommand(ChatHandler* handler)
    {
        Player* player = handler->GetPlayer();
        if (!player)
            return false;
        sSimpleAttune->PrintStatsSummary(handler, player);
        return true;
    }

    static bool HandleListCommand(ChatHandler* handler)
    {
        Player* player = handler->GetPlayer();
        if (!player)
            return false;
        sSimpleAttune->PrintEquippedProgress(handler, player);
        return true;
    }

    static bool HandleCheckCommand(ChatHandler* handler, Optional<Tail> args)
    {
        Player* player = handler->GetPlayer();
        if (!player)
            return false;

        if (!args || args->empty())
        {
            handler->SendSysMessage("|cff00ff88[SimpleAttune]|r Usage: .attune check <itemLink | itemId [randomPropId]>");
            return true;
        }

        std::string raw(*args);
        uint32 itemId = 0;
        int32 randomPropId = 0;

        std::size_t hpos = raw.find("Hitem:");
        if (hpos != std::string::npos)
        {
            std::size_t start = hpos + 6;
            std::size_t end = raw.find('|', start);
            std::string body = (end != std::string::npos) ? raw.substr(start, end - start) : raw.substr(start);

            std::vector<std::string> fields;
            std::stringstream ss(body);
            std::string token;
            while (std::getline(ss, token, ':'))
                fields.push_back(token);

            if (!fields.empty() && !fields[0].empty())
                itemId = static_cast<uint32>(std::strtoul(fields[0].c_str(), nullptr, 10));
            if (fields.size() >= 7 && !fields[6].empty())
                randomPropId = static_cast<int32>(std::strtol(fields[6].c_str(), nullptr, 10));
        }
        else
        {
            std::istringstream iss(raw);
            if (!(iss >> itemId))
            {
                handler->SendSysMessage("|cff00ff88[SimpleAttune]|r Usage: .attune check <itemLink | itemId [randomPropId]>");
                return true;
            }
            iss >> randomPropId;
        }

        if (itemId == 0)
        {
            handler->SendSysMessage("|cff00ff88[SimpleAttune]|r Usage: .attune check <itemLink | itemId [randomPropId]>");
            return true;
        }

        sSimpleAttune->PrintItemCheck(handler, player, itemId, randomPropId);
        return true;
    }

    static bool HandleSyncCommand(ChatHandler* handler)
    {
        Player* player = handler->GetPlayer();
        if (!player)
            return false;
        sSimpleAttune->RecalculateAndApply(player);
        sSimpleAttune->SyncAllToClient(player);
        handler->SendSysMessage("|cff00ff88[SimpleAttune]|r Stats recalculated and synced to client.");
        return true;
    }

    static bool HandleRateCommand(ChatHandler* handler, Optional<float> newRate)
    {
        Player* player = handler->GetPlayer();
        if (!player)
            return false;

        if (!newRate)
        {
            handler->PSendSysMessage("|cff00ff88[SimpleAttune]|r {}'s Attune XP rate: |cffffff00{:.2f}x{}|r (Server default: {:.2f}x | Usage: .attune rate <number>, or 0 to reset)",
                player->GetName(), sSimpleAttune->GetXPRateForPlayer(player),
                sSimpleAttune->HasCharacterXPRate(player) ? " (override)" : "",
                sSimpleAttune->GetXPRate());
            return true;
        }

        if (*newRate <= 0.0f)
        {
            sSimpleAttune->ClearCharacterXPRate(player);
            handler->PSendSysMessage("|cff00ff88[SimpleAttune]|r Cleared {}'s personal XP rate override (now using server default |cffffff00{:.2f}x|r).",
                player->GetName(), sSimpleAttune->GetXPRate());
            return true;
        }

        float val = std::clamp(*newRate, 0.01f, 1000.0f);
        sSimpleAttune->SetCharacterXPRate(player, val);
        handler->PSendSysMessage("|cff00ff88[SimpleAttune]|r Set {}'s personal Attune XP rate to |cffffff00{:.2f}x|r (only affects this character; use .attune rate 0 to reset).",
            player->GetName(), val);
        return true;
    }
};

void AddSC_simple_attune()
{
    new SimpleAttuneWorldScript();
    new SimpleAttuneUnitScript();
    new SimpleAttunePlayerScript();
    new SimpleAttuneCommandScript();
}
