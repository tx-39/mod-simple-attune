#ifndef MOD_SIMPLE_ATTUNE_H
#define MOD_SIMPLE_ATTUNE_H

#include "Define.h"
#include "Player.h"
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

class ChatHandler;
class Map;

struct AttuneKey
{
    uint32 itemEntry = 0;
    int32 randomPropId = 0;

    bool operator==(AttuneKey const& other) const
    {
        return itemEntry == other.itemEntry && randomPropId == other.randomPropId;
    }
};

struct AttuneKeyHash
{
    std::size_t operator()(AttuneKey const& k) const noexcept
    {
        return (static_cast<std::size_t>(k.itemEntry) << 32) ^ static_cast<uint32>(k.randomPropId);
    }
};

struct AttuneProgress
{
    double xp = 0.0;
    double xpRequired = 100.0;
    bool attuned = false;
    bool dirty = false;
};

struct AttuneStatTotals
{
    int32 strength = 0;
    int32 agility = 0;
    int32 stamina = 0;
    int32 intellect = 0;
    int32 spirit = 0;
    int32 armor = 0;
    int32 health = 0;
    int32 mana = 0;
    int32 attackPower = 0;
    int32 rangedAttackPower = 0;
    int32 spellPower = 0;
    int32 spellPenetration = 0;
    std::array<int32, MAX_SPELL_SCHOOL> schoolSp{};
    int32 manaRegen = 0;
    int32 healthRegen = 0;
    int32 blockValue = 0;
    int32 resHoly = 0;
    int32 resFire = 0;
    int32 resNature = 0;
    int32 resFrost = 0;
    int32 resShadow = 0;
    int32 resArcane = 0;
    std::array<int32, MAX_COMBAT_RATING> ratings{};
};

class SimpleAttuneMgr
{
public:
    static SimpleAttuneMgr* instance();

    void LoadConfig();
    void EnsureDatabaseTable();
    void BuildQuestMinLevelCache();
    void BuildSchoolSpellDamageCache();

    bool IsEnabled() const { return _enabled; }
    float GetXPRate() const { return _xpRate; }
    float GetXPRateForPlayer(Player const* player) const;
    bool HasCharacterXPRate(Player const* player) const;
    void SetCharacterXPRate(Player* player, float rate);
    void ClearCharacterXPRate(Player* player);

    bool IsRealPlayer(Player const* player) const;
    bool IsItemAttunableGlobally(ItemTemplate const* proto) const;
    uint32 GetEffectiveRequiredLevel(ItemTemplate const* proto) const;
    bool MatchesPrimaryArmorClass(uint8 playerClass, ItemTemplate const* proto) const;
    bool CanCharacterBenefitFromItem(Player* player, ItemTemplate const* proto) const;
    double CalculateRequiredXP(ItemTemplate const* proto) const;
    double GetArmorPctForItem(ItemTemplate const* proto) const;
    double GetInstanceDifficultyMultiplier(Map const* map) const;

    void OnLogin(Player* player);
    void OnLogout(Player* player);
    void OnLevelChanged(Player* player);
    void OnUnitDeath(Unit* unit, Unit* killer);
    void OnCompleteQuest(Player* player, Quest const* quest);

    void AwardEquippedAttuneXP(Player* player, double xpGain);
    void RecalculateAndApply(Player* player);
    void FlushAccount(uint32 accountId);
    void SyncAllToClient(Player* player);
    void SyncSingleToClient(Player* player, AttuneKey const& key, AttuneProgress const& prog);

    void PrintStatsSummary(ChatHandler* handler, Player* player);
    void PrintEquippedProgress(ChatHandler* handler, Player* player);
    void PrintItemCheck(ChatHandler* handler, Player* player, uint32 itemId, int32 randomPropId);

private:
    SimpleAttuneMgr() = default;

    using AccountAttuneMap = std::unordered_map<AttuneKey, AttuneProgress, AttuneKeyHash>;

    AccountAttuneMap& GetOrLoadAccount(uint32 accountId);
    void SendAddonPayload(Player* player, std::string const& payload);
    void ApplyStatDelta(Player* player, AttuneStatTotals const& oldT, AttuneStatTotals const& newT);
    void RemoveSchoolSpAuras(Player* player);
    std::string BuildItemLink(ItemTemplate const* proto, int32 randomPropId = 0) const;

    bool _enabled = true;
    uint32 _minQuality = ITEM_QUALITY_UNCOMMON;
    bool _allowWeapons = false;
    float _xpRate = 1.0f;
    double _statPct = 0.20;
    double _resistancePct = 0.20;
    double _randomEnchantPct = 0.10;
    double _armorPctCloth = 0.20;
    double _armorPctMisc = 0.20;
    double _armorPctLeather = 0.10;
    double _armorPctMail = 0.07;
    double _armorPctPlate = 0.05;
    double _armorPctShield = 0.03;
    bool _attuneAllQuestRewards = true;
    bool _enforcePrimaryArmor = true;
    bool _splitXP = true;
    float _worldKillRange = 100.0f;

    double _rankMultNormal = 1.0;
    double _rankMultRare = 2.0;
    double _rankMultElite = 2.5;
    double _rankMultRareElite = 3.0;
    double _rankMultBoss = 6.0;

    double _diffMultDungeon5N = 1.25;
    double _diffMultDungeon5H = 1.75;
    double _diffMultRaid10N = 2.00;
    double _diffMultRaid15N = 2.25;
    double _diffMultRaid10H = 2.50;
    double _diffMultRaid25N = 2.75;
    double _diffMultRaid25H = 3.50;

    double _questXPMult = 5.0;

    std::array<uint32, MAX_SPELL_SCHOOL> _schoolSpCarrierSpell{};
    std::array<uint8, MAX_SPELL_SCHOOL> _schoolSpCarrierEffIdx{};
    std::unordered_map<uint32, uint32> _questItemMinLevel;
    std::unordered_map<uint32, AccountAttuneMap> _accountData;
    std::unordered_map<ObjectGuid, AttuneStatTotals> _appliedStats;
    std::unordered_map<uint32, float> _charXPRates;
};

#define sSimpleAttune SimpleAttuneMgr::instance()

#endif
