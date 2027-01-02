local ADDON_PREFIX = "SATT"
local itemData = {} -- ["itemId:randomPropId"] = { state = 1|2|3, bps = 0..10000 }
local slotBars = {}

local scanTooltip = CreateFrame("GameTooltip", "SimpleAttuneScanTooltip", nil, "GameTooltipTemplate")
scanTooltip:SetOwner(WorldFrame, "ANCHOR_NONE")

local INVALID_EQUIP_LOC = {
    [""] = true,
    INVTYPE_NON_EQUIP = true,
    INVTYPE_BODY = true,
    INVTYPE_BAG = true,
    INVTYPE_TABARD = true,
    INVTYPE_AMMO = true,
    INVTYPE_QUIVER = true,
}

local function GetItemKeyFromLink(link)
    if not link then return nil end
    local id, rp = string.match(link, "item:(%d+):%-?%d*:%-?%d*:%-?%d*:%-?%d*:%-?%d*:(%-?%d*)")
    if id then
        return tostring(tonumber(id)) .. ":" .. tostring(tonumber(rp) or 0)
    end
    local simpleId = string.match(link, "item:(%d+)")
    if simpleId then
        return tostring(tonumber(simpleId)) .. ":0"
    end
    return nil
end

local function IsEligibleArmorSlot(link)
    if not link then return false end
    local _, _, quality, _, _, itemType, _, _, equipLoc = GetItemInfo(link)
    if not quality or quality < 2 then return false end
    if itemType ~= "Armor" then return false end
    if not equipLoc or INVALID_EQUIP_LOC[equipLoc] then return false end
    return true
end

local function TooltipHasPassiveStatEquipLine(tooltip)
    if not tooltip then return false end
    local name = tooltip:GetName()
    if not name then return false end
    local numLines = tooltip:NumLines()
    for i = 2, numLines do
        local left = _G[name .. "TextLeft" .. i]
        if left then
            local text = left:GetText()
            if text and string.find(text, "^Equip: ") then
                local low = string.lower(text)
                -- Ignore proc / conditional / temporary duration effects
                if not string.find(low, "chance")
                   and not string.find(low, "for %d+ sec")
                   and not string.find(low, "cooldown")
                   and not string.find(low, "when ")
                   and not string.find(low, "whenever ")
                   and not string.find(low, "attacks ")
                   and not string.find(low, "casts ") then
                    if string.find(low, "attack power")
                       or string.find(low, "spell power")
                       or string.find(low, "spell penetration")
                       or string.find(low, "damage done by ")
                       or string.find(low, "damage and healing")
                       or string.find(low, "healing done")
                       or string.find(low, "rating by %d+")
                       or string.find(low, "mana per 5")
                       or string.find(low, "health per 5")
                       or string.find(low, "block value")
                       or string.find(low, "armor by %d+")
                       or string.find(low, "resistance") then
                        return true
                    end
                end
            end
        end
    end
    return false
end

local function HasAttunableStatsClient(link, tooltip)
    if not link then return false end

    -- 1. Check native WoW 3.3.5a GetItemStats (covers Armor, Resistances, Primary Stats, Ratings, Random Enchants)
    local stats = GetItemStats(link)
    if stats then
        for k, v in pairs(stats) do
            if type(v) == "number" and v > 0
               and not string.find(k, "^EMPTY_SOCKET_")
               and k ~= "ITEM_MOD_DAMAGE_PER_SECOND_SHORT"
               then
                return true
            end
        end
    end

    -- 2. Fallback: scan green passive "Equip: ..." stat lines (legacy AP/SP/MP5/HP5/Rating spells)
    if tooltip then
        return TooltipHasPassiveStatEquipLine(tooltip)
    else
        scanTooltip:ClearLines()
        scanTooltip:SetHyperlink(link)
        return TooltipHasPassiveStatEquipLine(scanTooltip)
    end
end

local function IsRestrictedToOtherClass(tooltip)
    if not tooltip then return false end
    local localizedClass = UnitClass("player")
    if not localizedClass then return false end
    local name = tooltip:GetName()
    if not name then return false end
    local numLines = tooltip:NumLines()
    for i = 2, numLines do
        local left = _G[name .. "TextLeft" .. i]
        if left then
            local text = left:GetText()
            if text and string.find(text, "^Classes: ") then
                return not string.find(text, localizedClass, 1, true)
            end
        end
    end
    return false
end

local function CanClassAttuneItem(link, tooltip)
    if not IsEligibleArmorSlot(link) then return false end
    if not HasAttunableStatsClient(link, tooltip) then return false end
    if IsRestrictedToOtherClass(tooltip) then return false end

    local _, _, _, itemLevel, itemMinLevel, _, itemSubType, _, equipLoc = GetItemInfo(link)

    if itemSubType == "Miscellaneous" or equipLoc == "INVTYPE_CLOAK" then
        return true
    end

    local _, classToken = UnitClass("player")

    if itemSubType == "Shields" then
        return classToken == "WARRIOR" or classToken == "PALADIN" or classToken == "SHAMAN"
    elseif itemSubType == "Idols" then
        return classToken == "DRUID"
    elseif itemSubType == "Totems" then
        return classToken == "SHAMAN"
    elseif itemSubType == "Librams" then
        return classToken == "PALADIN"
    elseif itemSubType == "Sigils" then
        return classToken == "DEATHKNIGHT"
    end

    local tierLvl = (itemMinLevel and itemMinLevel > 0) and itemMinLevel or ((itemLevel and itemLevel >= 45) and 40 or 1)

    if classToken == "MAGE" or classToken == "PRIEST" or classToken == "WARLOCK" then
        return itemSubType == "Cloth"
    elseif classToken == "DRUID" or classToken == "ROGUE" then
        return itemSubType == "Leather"
    elseif classToken == "HUNTER" or classToken == "SHAMAN" then
        if tierLvl < 40 then
            return itemSubType == "Leather"
        else
            return itemSubType == "Mail"
        end
    elseif classToken == "WARRIOR" or classToken == "PALADIN" then
        if tierLvl < 40 then
            return itemSubType == "Mail"
        else
            return itemSubType == "Plate"
        end
    elseif classToken == "DEATHKNIGHT" then
        return itemSubType == "Plate"
    end

    return false
end

local function AddAttuneTooltipLine(tooltip)
    if tooltip._simpleAttuneAdded then return end
    local _, link = tooltip:GetItem()
    if not link then return end
    local key = GetItemKeyFromLink(link)
    if not key then return end

    local entry = itemData[key]
    if entry then
        if entry.state == 2 then
            tooltip:AddLine("Attuned (active)", 0.2, 1.0, 0.4)
            tooltip._simpleAttuneAdded = true
            tooltip:Show()
            return
        elseif entry.state == 3 then
            tooltip:AddLine("Attuned (inactive)", 1.0, 0.65, 0.15)
            tooltip._simpleAttuneAdded = true
            tooltip:Show()
            return
        elseif entry.state == 1 then
            if CanClassAttuneItem(link, tooltip) then
                local pct = string.format("%.2f%%", (entry.bps or 0) / 100.0)
                tooltip:AddDoubleLine("Attuned XP", pct, 0.68, 0.56, 1.0, 0.55, 0.95, 0.55)
            elseif IsEligibleArmorSlot(link) and HasAttunableStatsClient(link, tooltip) then
                tooltip:AddLine("Not Attuned (other class)", 0.60, 0.68, 0.78)
            end
            tooltip._simpleAttuneAdded = true
            tooltip:Show()
            return
        end
    else
        if not IsEligibleArmorSlot(link) then return end

        if not HasAttunableStatsClient(link, tooltip) then
            tooltip:AddLine("No Attunable Stats", 0.55, 0.55, 0.55)
            tooltip._simpleAttuneAdded = true
            tooltip:Show()
            return
        end

        if CanClassAttuneItem(link, tooltip) then
            tooltip:AddDoubleLine("Attuned XP", "0.00%", 0.68, 0.56, 1.0, 0.75, 0.75, 0.75)
            tooltip._simpleAttuneAdded = true
            tooltip:Show()
            return
        else
            tooltip:AddLine("Not Attuned (other class)", 0.60, 0.68, 0.78)
            tooltip._simpleAttuneAdded = true
            tooltip:Show()
            return
        end
    end
end

local function HookTooltip(tooltip)
    if not tooltip or tooltip._simpleAttuneHooked then return end
    tooltip._simpleAttuneHooked = true
    tooltip:HookScript("OnTooltipSetItem", AddAttuneTooltipLine)
    tooltip:HookScript("OnTooltipCleared", function(self)
        self._simpleAttuneAdded = nil
    end)
    tooltip:HookScript("OnHide", function(self)
        self._simpleAttuneAdded = nil
    end)
end

local function HookAllTooltips()
    HookTooltip(GameTooltip)
    HookTooltip(ItemRefTooltip)
    HookTooltip(ShoppingTooltip1)
    HookTooltip(ShoppingTooltip2)
    HookTooltip(ShoppingTooltip3)
    HookTooltip(ItemRefShoppingTooltip1)
    HookTooltip(ItemRefShoppingTooltip2)
    HookTooltip(ItemRefShoppingTooltip3)
    HookTooltip(_G.AtlasLootTooltip)
    HookTooltip(_G.AtlasLootTooltip2)
end

HookAllTooltips()

-- Character Sheet vertical progress bars
local PAPERDOLL_SLOTS = {
    { "CharacterHeadSlot", 1 },
    { "CharacterNeckSlot", 2 },
    { "CharacterShoulderSlot", 3 },
    { "CharacterBackSlot", 15 },
    { "CharacterChestSlot", 5 },
    { "CharacterWristSlot", 9 },
    { "CharacterHandsSlot", 10 },
    { "CharacterWaistSlot", 6 },
    { "CharacterLegsSlot", 7 },
    { "CharacterFeetSlot", 8 },
    { "CharacterFinger0Slot", 11 },
    { "CharacterFinger1Slot", 12 },
    { "CharacterTrinket0Slot", 13 },
    { "CharacterTrinket1Slot", 14 },
    { "CharacterSecondaryHandSlot", 17 },
    { "CharacterRangedSlot", 18 },
}

local function EnsureSlotBar(slotName)
    if slotBars[slotName] then return slotBars[slotName] end
    local btn = _G[slotName]
    if not btn then return nil end

    local bg = btn:CreateTexture(nil, "OVERLAY")
    bg:SetPoint("BOTTOMLEFT", btn, "BOTTOMLEFT", 2, 2)
    bg:SetWidth(5)
    bg:SetHeight(33)
    bg:SetTexture(0, 0, 0, 0.75)
    bg:Hide()

    local fill = btn:CreateTexture(nil, "OVERLAY")
    fill:SetPoint("BOTTOMLEFT", bg, "BOTTOMLEFT", 1, 1)
    fill:SetWidth(3)
    fill:SetHeight(1)
    fill:SetTexture(0.15, 0.95, 0.25, 0.95)
    fill:Hide()

    slotBars[slotName] = { bg = bg, fill = fill }
    return slotBars[slotName]
end

local function UpdateSlotBars()
    for _, info in ipairs(PAPERDOLL_SLOTS) do
        local bar = EnsureSlotBar(info[1])
        if bar then
            local link = GetInventoryItemLink("player", info[2])
            if link and CanClassAttuneItem(link, nil) then
                local key = GetItemKeyFromLink(link)
                local entry = key and itemData[key]
                if entry and entry.state >= 2 then
                    bar.bg:Hide()
                    bar.fill:Hide()
                else
                    local pct = entry and ((entry.bps or 0) / 10000.0) or 0.0
                    local h = math.max(1, math.floor(31 * pct + 0.5))
                    bar.bg:Show()
                    bar.fill:SetHeight(h)
                    if pct > 0 then
                        bar.fill:SetTexture(0.15, 0.95, 0.25, 0.95)
                    else
                        bar.fill:SetTexture(0.45, 0.45, 0.55, 0.85)
                    end
                    bar.fill:Show()
                end
            else
                bar.bg:Hide()
                bar.fill:Hide()
            end
        end
    end
end

if PaperDollFrame then
    PaperDollFrame:HookScript("OnShow", UpdateSlotBars)
end

local frame = CreateFrame("Frame")
frame:RegisterEvent("ADDON_LOADED")
frame:RegisterEvent("CHAT_MSG_ADDON")
frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:RegisterEvent("UNIT_INVENTORY_CHANGED")

frame:SetScript("OnEvent", function(_, event, arg1, arg2)
    if event == "ADDON_LOADED" then
        HookAllTooltips()
        if arg1 == "SimpleAttune" then
            SimpleAttuneCache = SimpleAttuneCache or {}
            itemData = SimpleAttuneCache
            UpdateSlotBars()
        end
    elseif event == "PLAYER_ENTERING_WORLD" then
        HookAllTooltips()
        SimpleAttuneCache = SimpleAttuneCache or {}
        itemData = SimpleAttuneCache
        UpdateSlotBars()
    elseif event == "UNIT_INVENTORY_CHANGED" then
        if arg1 == "player" then
            UpdateSlotBars()
        end
    elseif event == "CHAT_MSG_ADDON" and arg1 == ADDON_PREFIX and arg2 then
        if arg2 == "C" then
            SimpleAttuneCache = {}
            itemData = SimpleAttuneCache
            UpdateSlotBars()
        elseif string.sub(arg2, 1, 2) == "S:" then
            local body = string.sub(arg2, 3)
            for token in string.gmatch(body, "[^;]+") do
                local id, rp, st, bps = string.match(token, "(%d+):(%-?%d+),(%d+),(%d+)")
                if id then
                    itemData[id .. ":" .. rp] = { state = tonumber(st), bps = tonumber(bps) }
                end
            end
            UpdateSlotBars()
        elseif string.sub(arg2, 1, 2) == "U:" then
            local id, rp, st, bps = string.match(string.sub(arg2, 3), "(%d+):(%-?%d+),(%d+),(%d+)")
            if id then
                itemData[id .. ":" .. rp] = { state = tonumber(st), bps = tonumber(bps) }
                UpdateSlotBars()
            end
        end
    end
end)
