#include "SimpleAttune.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "QuestDef.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

using namespace Acore::ChatCommands;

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
    _armorPctCloth         = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Cloth", 0.20f)), 0.0, 5.0);
    _armorPctMisc          = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Misc", 0.20f)), 0.0, 5.0);
    _armorPctLeather       = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Leather", 0.10f)), 0.0, 5.0);
    _armorPctMail          = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Mail", 0.07f)), 0.0, 5.0);
    _armorPctPlate         = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Plate", 0.05f)), 0.0, 5.0);
    _armorPctShield        = std::clamp(static_cast<double>(sConfigMgr->GetOption<float>("SimpleAttune.ArmorPct.Shield", 0.03f)), 0.0, 5.0);
    _attuneAllQuestRewards = sConfigMgr->GetOption<bool>("SimpleAttune.AttuneAllQuestRewards", true);
    _enforcePrimaryArmor   = sConfigMgr->GetOption<bool>("SimpleAttune.EnforcePrimaryArmor", true);
    _maxMobLevelBelowItem  = sConfigMgr->GetOption<uint32>("SimpleAttune.MaxMobLevelBelowItem", 10);
}

void SimpleAttuneMgr::EnsureDatabaseTable()
{
    CharacterDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `account_item_attune` ("
        "  `account_id` INT UNSIGNED NOT NULL,"
        "  `item_entry` INT UNSIGNED NOT NULL,"
        "  `xp` DOUBLE NOT NULL DEFAULT 0,"
        "  `xp_required` DOUBLE NOT NULL DEFAULT 100,"
        "  `attuned` TINYINT UNSIGNED NOT NULL DEFAULT 0,"
        "  `updated_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,"
        "  PRIMARY KEY (`account_id`, `item_entry`)"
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

bool SimpleAttuneMgr::IsRealPlayer(Player const* player) const
{
    if (!player || !player->GetSession())
        return false;
    return !player->GetSession()->IsHeadless();
}

static bool IsPassiveStatAura(AuraType aura)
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

static bool HasAttunableStats(ItemTemplate const* proto)
{
    if (!proto)
        return false;
    if (proto->Armor > 0)
        return true;
    for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
    {
        if (proto->ItemStat[i].ItemStatValue > 0)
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
            if (eff.Effect == SPELL_EFFECT_APPLY_AURA && IsPassiveStatAura(eff.ApplyAuraName) && eff.CalcValue() > 0)
                return true;
        }
    }
    return false;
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

    // Cloaks are tagged as Cloth subclass in 3.3.5a, so always exempt them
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
    return std::max(100.0, 200.0 + (ilvl * ilvl * 1.5));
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

std::string SimpleAttuneMgr::BuildItemLink(ItemTemplate const* proto) const
{
    static char const* qualityColors[] = {
        "ff9d9d9d", "ffffffff", "ff1eff00", "ff0070dd", "ffa335ee", "ffff8000", "ffe6cc80"
    };
    uint32 q = std::min<uint32>(proto->Quality, 6);
    std::ostringstream ss;
    ss << "|c" << qualityColors[q] << "|Hitem:" << proto->ItemId << ":0:0:0:0:0:0:0:0|h[" << proto->Name1 << "]|h|r";
    return ss.str();
}

std::unordered_map<uint32, AttuneProgress>& SimpleAttuneMgr::GetOrLoadAccount(uint32 accountId)
{
    auto it = _accountData.find(accountId);
    if (it != _accountData.end())
        return it->second;

    auto& map = _accountData[accountId];
    QueryResult res = CharacterDatabase.Query(
        "SELECT item_entry, xp, xp_required, attuned FROM account_item_attune WHERE account_id = {}", accountId);
    if (res)
    {
        do
        {
            Field* fields = res->Fetch();
            uint32 entry = fields[0].Get<uint32>();
            AttuneProgress p;
            p.xp = fields[1].Get<double>();
            p.xpRequired = std::max(1.0, fields[2].Get<double>());
            p.attuned = fields[3].Get<uint8>() != 0;
            p.dirty = false;
            map[entry] = p;
        } while (res->NextRow());
    }
    return map;
}

void SimpleAttuneMgr::FlushAccount(uint32 accountId)
{
    auto it = _accountData.find(accountId);
    if (it == _accountData.end())
        return;

    for (auto& [entry, prog] : it->second)
    {
        if (!prog.dirty)
            continue;
        CharacterDatabase.Execute(
            "INSERT INTO account_item_attune (account_id, item_entry, xp, xp_required, attuned) "
            "VALUES ({}, {}, {:.4f}, {:.4f}, {}) "
            "ON DUPLICATE KEY UPDATE xp = VALUES(xp), xp_required = VALUES(xp_required), attuned = VALUES(attuned)",
            accountId, entry, prog.xp, prog.xpRequired, prog.attuned ? 1 : 0);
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

void SimpleAttuneMgr::SyncSingleToClient(Player* player, uint32 itemEntry, AttuneProgress const& prog)
{
    if (!IsRealPlayer(player))
        return;
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemEntry);
    uint8 state = 1; // in progress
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
    ss << "U:" << itemEntry << "," << static_cast<uint32>(state) << "," << pctBps;
    SendAddonPayload(player, ss.str());
}

void SimpleAttuneMgr::SyncAllToClient(Player* player)
{
    if (!IsRealPlayer(player))
        return;

    SendAddonPayload(player, "C"); // clear client cache before full sync

    uint32 accountId = player->GetSession()->GetAccountId();
    auto const& map = GetOrLoadAccount(accountId);

    std::string chunk = "S:";
    bool first = true;
    for (auto const& [entry, prog] : map)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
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
        part << entry << "," << static_cast<uint32>(state) << "," << pctBps;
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
    applyFlat(UNIT_MOD_HEALTH,         BASE_VALUE,  newT.health - oldT.health);
    applyFlat(UNIT_MOD_MANA,           BASE_VALUE,  newT.mana - oldT.mana);
    applyFlat(UNIT_MOD_ATTACK_POWER,        TOTAL_VALUE, newT.attackPower - oldT.attackPower);
    applyFlat(UNIT_MOD_ATTACK_POWER_RANGED, TOTAL_VALUE, newT.rangedAttackPower - oldT.rangedAttackPower);

    int32 spDelta = newT.spellPower - oldT.spellPower;
    if (spDelta > 0)      player->ApplySpellPowerBonus(spDelta, true);
    else if (spDelta < 0) player->ApplySpellPowerBonus(-spDelta, false);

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

    double str = 0, agi = 0, sta = 0, intel = 0, spi = 0;
    double armor = 0, health = 0, mana = 0;
    double ap = 0, rap = 0, sp = 0, mp5 = 0, hp5 = 0, bv = 0;
    std::array<double, MAX_COMBAT_RATING> ratings{};

    for (auto const& [entry, prog] : map)
    {
        if (!prog.attuned)
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
        if (!CanCharacterBenefitFromItem(player, proto))
            continue;

        if (proto->Armor > 0)
            armor += static_cast<double>(proto->Armor) * GetArmorPctForItem(proto);

        for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
        {
            int32 val = proto->ItemStat[i].ItemStatValue;
            if (val <= 0)
                continue;
            double scaled = static_cast<double>(val) * _statPct;
            switch (proto->ItemStat[i].ItemStatType)
            {
                case ITEM_MOD_MANA:                     mana += scaled; break;
                case ITEM_MOD_HEALTH:                   health += scaled; break;
                case ITEM_MOD_AGILITY:                  agi += scaled; break;
                case ITEM_MOD_STRENGTH:                 str += scaled; break;
                case ITEM_MOD_INTELLECT:                intel += scaled; break;
                case ITEM_MOD_SPIRIT:                   spi += scaled; break;
                case ITEM_MOD_STAMINA:                  sta += scaled; break;
                case ITEM_MOD_DEFENSE_SKILL_RATING:     ratings[CR_DEFENSE_SKILL] += scaled; break;
                case ITEM_MOD_DODGE_RATING:             ratings[CR_DODGE] += scaled; break;
                case ITEM_MOD_PARRY_RATING:             ratings[CR_PARRY] += scaled; break;
                case ITEM_MOD_BLOCK_RATING:             ratings[CR_BLOCK] += scaled; break;
                case ITEM_MOD_HIT_MELEE_RATING:         ratings[CR_HIT_MELEE] += scaled; break;
                case ITEM_MOD_HIT_RANGED_RATING:        ratings[CR_HIT_RANGED] += scaled; break;
                case ITEM_MOD_HIT_SPELL_RATING:         ratings[CR_HIT_SPELL] += scaled; break;
                case ITEM_MOD_CRIT_MELEE_RATING:        ratings[CR_CRIT_MELEE] += scaled; break;
                case ITEM_MOD_CRIT_RANGED_RATING:       ratings[CR_CRIT_RANGED] += scaled; break;
                case ITEM_MOD_CRIT_SPELL_RATING:        ratings[CR_CRIT_SPELL] += scaled; break;
                case ITEM_MOD_HASTE_MELEE_RATING:       ratings[CR_HASTE_MELEE] += scaled; break;
                case ITEM_MOD_HASTE_RANGED_RATING:      ratings[CR_HASTE_RANGED] += scaled; break;
                case ITEM_MOD_HASTE_SPELL_RATING:       ratings[CR_HASTE_SPELL] += scaled; break;
                case ITEM_MOD_HIT_RATING:
                    ratings[CR_HIT_MELEE] += scaled;
                    ratings[CR_HIT_RANGED] += scaled;
                    ratings[CR_HIT_SPELL] += scaled;
                    break;
                case ITEM_MOD_CRIT_RATING:
                    ratings[CR_CRIT_MELEE] += scaled;
                    ratings[CR_CRIT_RANGED] += scaled;
                    ratings[CR_CRIT_SPELL] += scaled;
                    break;
                case ITEM_MOD_RESILIENCE_RATING:
                    ratings[CR_CRIT_TAKEN_MELEE] += scaled;
                    ratings[CR_CRIT_TAKEN_RANGED] += scaled;
                    ratings[CR_CRIT_TAKEN_SPELL] += scaled;
                    break;
                case ITEM_MOD_HASTE_RATING:
                    ratings[CR_HASTE_MELEE] += scaled;
                    ratings[CR_HASTE_RANGED] += scaled;
                    ratings[CR_HASTE_SPELL] += scaled;
                    break;
                case ITEM_MOD_EXPERTISE_RATING:         ratings[CR_EXPERTISE] += scaled; break;
                case ITEM_MOD_ATTACK_POWER:
                    ap += scaled;
                    rap += scaled;
                    break;
                case ITEM_MOD_RANGED_ATTACK_POWER:      rap += scaled; break;
                case ITEM_MOD_MANA_REGENERATION:        mp5 += scaled; break;
                case ITEM_MOD_ARMOR_PENETRATION_RATING: ratings[CR_ARMOR_PENETRATION] += scaled; break;
                case ITEM_MOD_SPELL_POWER:
                case ITEM_MOD_SPELL_HEALING_DONE:
                case ITEM_MOD_SPELL_DAMAGE_DONE:        sp += scaled; break;
                case ITEM_MOD_HEALTH_REGEN:             hp5 += scaled; break;
                case ITEM_MOD_BLOCK_VALUE:              bv += scaled; break;
                default: break;
            }
        }

        // Also absorb passive "Equip: ..." stat spells (AP, RAP, SP, MP5, HP5, Ratings, Block, Stats)
        for (uint32 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
        {
            if (proto->Spells[s].SpellId <= 0 || proto->Spells[s].SpellTrigger != ITEM_SPELLTRIGGER_ON_EQUIP)
                continue;
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(proto->Spells[s].SpellId);
            if (!spellInfo)
                continue;

            double spellSpMax = 0.0;
            for (uint8 e = 0; e < MAX_SPELL_EFFECTS; ++e)
            {
                SpellEffectInfo const& eff = spellInfo->Effects[e];
                if (eff.Effect != SPELL_EFFECT_APPLY_AURA)
                    continue;
                int32 val = eff.CalcValue();
                if (val <= 0)
                    continue;
                double scaled = static_cast<double>(val) * _statPct;
                switch (eff.ApplyAuraName)
                {
                    case SPELL_AURA_MOD_ATTACK_POWER:
                        ap += scaled;
                        break;
                    case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
                        rap += scaled;
                        break;
                    case SPELL_AURA_MOD_DAMAGE_DONE:
                        if ((eff.MiscValue & SPELL_SCHOOL_MASK_MAGIC) == SPELL_SCHOOL_MASK_MAGIC)
                            spellSpMax = std::max(spellSpMax, scaled);
                        break;
                    case SPELL_AURA_MOD_HEALING_DONE:
                        spellSpMax = std::max(spellSpMax, scaled);
                        break;
                    case SPELL_AURA_MOD_POWER_REGEN:
                        if (eff.MiscValue == POWER_MANA)
                            mp5 += scaled;
                        break;
                    case SPELL_AURA_MOD_REGEN:
                    case SPELL_AURA_MOD_HEALTH_REGEN_IN_COMBAT:
                        hp5 += scaled;
                        break;
                    case SPELL_AURA_MOD_SHIELD_BLOCKVALUE:
                        bv += scaled;
                        break;
                    case SPELL_AURA_MOD_RATING:
                        for (uint32 cr = 0; cr < MAX_COMBAT_RATING; ++cr)
                        {
                            if (eff.MiscValue & (1 << cr))
                                ratings[cr] += scaled;
                        }
                        break;
                    case SPELL_AURA_MOD_STAT:
                        if (eff.MiscValue < 0)
                        {
                            str += scaled; agi += scaled; sta += scaled; intel += scaled; spi += scaled;
                        }
                        else
                        {
                            switch (eff.MiscValue)
                            {
                                case STAT_STRENGTH:  str += scaled; break;
                                case STAT_AGILITY:   agi += scaled; break;
                                case STAT_STAMINA:   sta += scaled; break;
                                case STAT_INTELLECT: intel += scaled; break;
                                case STAT_SPIRIT:    spi += scaled; break;
                                default: break;
                            }
                        }
                        break;
                    case SPELL_AURA_MOD_RESISTANCE:
                        if (eff.MiscValue & SPELL_SCHOOL_MASK_NORMAL)
                            armor += static_cast<double>(val) * GetArmorPctForItem(proto);
                        break;
                    case SPELL_AURA_MOD_INCREASE_HEALTH:
                        health += scaled;
                        break;
                    case SPELL_AURA_MOD_INCREASE_ENERGY:
                        if (eff.MiscValue == POWER_MANA)
                            mana += scaled;
                        break;
                    default:
                        break;
                }
            }
            sp += spellSpMax;
        }
    }

    AttuneStatTotals newTotals;
    newTotals.strength          = static_cast<int32>(std::floor(str));
    newTotals.agility           = static_cast<int32>(std::floor(agi));
    newTotals.stamina           = static_cast<int32>(std::floor(sta));
    newTotals.intellect         = static_cast<int32>(std::floor(intel));
    newTotals.spirit            = static_cast<int32>(std::floor(spi));
    newTotals.armor             = static_cast<int32>(std::floor(armor));
    newTotals.health            = static_cast<int32>(std::floor(health));
    newTotals.mana              = static_cast<int32>(std::floor(mana));
    newTotals.attackPower       = static_cast<int32>(std::floor(ap));
    newTotals.rangedAttackPower = static_cast<int32>(std::floor(rap));
    newTotals.spellPower        = static_cast<int32>(std::floor(sp));
    newTotals.manaRegen         = static_cast<int32>(std::floor(mp5));
    newTotals.healthRegen       = static_cast<int32>(std::floor(hp5));
    newTotals.blockValue        = static_cast<int32>(std::floor(bv));
    for (uint32 cr = 0; cr < MAX_COMBAT_RATING; ++cr)
        newTotals.ratings[cr] = static_cast<int32>(std::floor(ratings[cr]));

    AttuneStatTotals& oldTotals = _appliedStats[player->GetGUID()];
    ApplyStatDelta(player, oldTotals, newTotals);
    oldTotals = newTotals;
}

void SimpleAttuneMgr::OnLogin(Player* player)
{
    if (!_enabled || !IsRealPlayer(player))
        return;
    _appliedStats.erase(player->GetGUID());
    RecalculateAndApply(player);
    SyncAllToClient(player);
}

void SimpleAttuneMgr::OnLogout(Player* player)
{
    if (!IsRealPlayer(player))
        return;
    FlushAccount(player->GetSession()->GetAccountId());
    _appliedStats.erase(player->GetGUID());
}

void SimpleAttuneMgr::OnLevelChanged(Player* player)
{
    if (!_enabled || !IsRealPlayer(player))
        return;
    RecalculateAndApply(player);
    SyncAllToClient(player);
}

void SimpleAttuneMgr::OnCreatureKillCredit(Player* player, Creature* killed)
{
    if (!_enabled || !IsRealPlayer(player) || !killed)
        return;
    if (killed->IsCritter() || killed->IsTotem() || killed->IsPet())
        return;

    uint32 accountId = player->GetSession()->GetAccountId();
    auto& map = GetOrLoadAccount(accountId);

    uint32 mobLvl = killed->GetLevel();
    double rankMult = 1.0;
    if (CreatureTemplate const* cInfo = killed->GetCreatureTemplate())
    {
        switch (cInfo->rank)
        {
            case CREATURE_ELITE_ELITE:     rankMult = 2.5; break;
            case CREATURE_ELITE_RAREELITE: rankMult = 3.0; break;
            case CREATURE_ELITE_WORLDBOSS: rankMult = 5.0; break;
            case CREATURE_ELITE_RARE:      rankMult = 2.0; break;
            default: break;
        }
    }

    double baseXpGain = (45.0 + static_cast<double>(mobLvl) * static_cast<double>(mobLvl) * 0.18) * rankMult * static_cast<double>(_xpRate);
    bool anyNewlyAttuned = false;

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

        // Anti-cheese while still allowing old-raid farming: mob must be within MaxMobLevelBelowItem of the ITEM's level
        uint32 itemReqLvl = GetEffectiveRequiredLevel(proto);
        if (itemReqLvl > _maxMobLevelBelowItem && mobLvl + _maxMobLevelBelowItem < itemReqLvl)
            continue;

        uint32 entry = proto->ItemId;
        auto& prog = map[entry];
        if (prog.attuned)
            continue;

        if (prog.xpRequired <= 1.0 || prog.xp == 0.0)
            prog.xpRequired = CalculateRequiredXP(proto);

        prog.xp += baseXpGain;
        prog.dirty = true;

        if (prog.xp >= prog.xpRequired)
        {
            prog.xp = prog.xpRequired;
            prog.attuned = true;
            anyNewlyAttuned = true;

            ChatHandler(player->GetSession()).PSendSysMessage(
                "|cff00ff88[SimpleAttune]|r {} attuned! ({}% stats permanently absorbed)",
                BuildItemLink(proto), static_cast<int32>(std::round(_statPct * 100.0)));
        }

        SyncSingleToClient(player, entry, prog);
    }

    if (anyNewlyAttuned)
    {
        FlushAccount(accountId);
        RecalculateAndApply(player);
    }
}

void SimpleAttuneMgr::OnCompleteQuest(Player* player, Quest const* quest)
{
    if (!_enabled || !_attuneAllQuestRewards || !IsRealPlayer(player) || !quest)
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

        auto& prog = map[itemId];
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
                "|cff00ff88[SimpleAttune]|r Quest reward attuned: {}", BuildItemLink(proto));
        }
        else
        {
            ChatHandler(player->GetSession()).PSendSysMessage(
                "|cffffaa00[SimpleAttune]|r Quest reward attuned for account (inactive): {}", BuildItemLink(proto));
        }

        SyncSingleToClient(player, itemId, prog);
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
    for (auto const& [entry, prog] : map)
    {
        if (!prog.attuned)
            continue;
        ++totalAttuned;
        if (CanCharacterBenefitFromItem(player, sObjectMgr->GetItemTemplate(entry)))
            ++activeAttuned;
    }

    auto const& t = _appliedStats[player->GetGUID()];
    handler->PSendSysMessage("|cff00ff88=== SimpleAttune Summary ===|r");
    handler->PSendSysMessage("Items Attuned: |cff00ff00{} active|r / {} total on account | XP Rate: |cffffff00{:.2f}x|r",
        activeAttuned, totalAttuned, _xpRate);
    handler->PSendSysMessage("Primary: +{} Str | +{} Agi | +{} Sta | +{} Int | +{} Spi | +{} Armor",
        t.strength, t.agility, t.stamina, t.intellect, t.spirit, t.armor);
    handler->PSendSysMessage("Power/Regen: +{} AP | +{} RAP | +{} SP | +{} MP5 | +{} HP5 | +{} BlockVal",
        t.attackPower, t.rangedAttackPower, t.spellPower, t.manaRegen, t.healthRegen, t.blockValue);
    handler->PSendSysMessage("Ratings: +{} Crit(M/R/S:{}/{}/{}) | +{} Hit(M/R/S:{}/{}/{}) | +{} Haste(M/R/S:{}/{}/{})",
        t.ratings[CR_CRIT_MELEE], t.ratings[CR_CRIT_MELEE], t.ratings[CR_CRIT_RANGED], t.ratings[CR_CRIT_SPELL],
        t.ratings[CR_HIT_MELEE], t.ratings[CR_HIT_MELEE], t.ratings[CR_HIT_RANGED], t.ratings[CR_HIT_SPELL],
        t.ratings[CR_HASTE_MELEE], t.ratings[CR_HASTE_MELEE], t.ratings[CR_HASTE_RANGED], t.ratings[CR_HASTE_SPELL]);
    handler->PSendSysMessage("Defense: +{} Def | +{} Dodge | +{} Parry | +{} Block | +{} Exp | +{} ArP | +{} Resil",
        t.ratings[CR_DEFENSE_SKILL], t.ratings[CR_DODGE], t.ratings[CR_PARRY], t.ratings[CR_BLOCK],
        t.ratings[CR_EXPERTISE], t.ratings[CR_ARMOR_PENETRATION], t.ratings[CR_CRIT_TAKEN_MELEE]);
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
        auto it = map.find(proto->ItemId);
        if (it == map.end())
            handler->PSendSysMessage("  {} : 0.00%", BuildItemLink(proto));
        else if (it->second.attuned)
            handler->PSendSysMessage("  {} : |cff00ff00Attuned (active)|r", BuildItemLink(proto));
        else
        {
            double pct = std::clamp(it->second.xp / std::max(1.0, it->second.xpRequired) * 100.0, 0.0, 99.99);
            handler->PSendSysMessage("  {} : |cffffff00{:.2f}%|r", BuildItemLink(proto), pct);
        }
    }
    if (!any)
        handler->SendSysMessage("No attunable Green+ armor/jewelry equipped.");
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
        LOG_INFO("module", "[SimpleAttune] Loaded (enabled={}, xpRate={:.2f}x)",
            sSimpleAttune->IsEnabled(), sSimpleAttune->GetXPRate());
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

    void OnPlayerCreatureKillCredit(Player* player, Creature* killed) override
    {
        sSimpleAttune->OnCreatureKillCredit(player, killed);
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
        if (!newRate)
        {
            handler->PSendSysMessage("|cff00ff88[SimpleAttune]|r Current Attune XP rate: |cffffff00{:.2f}x|r (Usage: .attune rate <number>)",
                sSimpleAttune->GetXPRate());
            return true;
        }
        float val = std::clamp(*newRate, 0.01f, 1000.0f);
        sSimpleAttune->SetXPRate(val);
        handler->PSendSysMessage("|cff00ff88[SimpleAttune]|r Attune XP rate set to |cffffff00{:.2f}x|r (live!).", val);
        return true;
    }
};

void AddSC_simple_attune()
{
    new SimpleAttuneWorldScript();
    new SimpleAttunePlayerScript();
    new SimpleAttuneCommandScript();
}
