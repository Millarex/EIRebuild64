#include "StdAfx.h"
#include "LootNorm.h"
#include "LootRules.h"
#include "WorldServer.h"
#include "../Combat/NewCombatSettings.h"
#include "../Diagnostics/GameJournal.h"
#include "../Items/ItemDatabase.h"
#include "../Items/ItemManager.h"
#include "../Modding/ModPackage.h"
#include "../Modding/ModRuntime.h"
#include "../Players/Player.h"
#include "../Units/UnitDatabase.h"
#include "MineralVeins.h"
#include <random>

namespace
{
using MineralVeins::Lower;

constexpr const char *kSeed = "loot.seed", *kDebt = "loot.debt";

std::string LootedMarker(CPlayer &player, CUnit &unit)
{
    return "loot.again." + Lower(player.party.szCurrentZone.GetString()) + "." + std::to_string(unit.GetID());
}

std::string SeenMarker(const std::string &form) { return "loot.seen." + form; }

void MarkSeen(CGSVariableSet &vars, CItem *item)
{
    if (!item)
        return;
    const SIDBItemGeneralShape *shape = nullptr;
    const auto type = item->GetTypeID();
    if (type == ITID_ITEM_WEAPON || type == ITID_ITEM_ARMOR)
        shape = item->GetShapeEntry();
    // Чертёж тоже знакомство с формой: ради него целая вещь и нужна.
    else if (type == ITID_ITEM_LOOT && static_cast<CItemLoot *>(item)->GetLootType() == IDBLIT_INSTRUCTION)
        shape = static_cast<CItemLoot *>(item)->GetInstructionShape();
    if (shape)
        vars.SetVar(SeenMarker(Lower(shape->szName.GetString())).c_str(), 1);
}

// Отметки лежат в переменных отряда и попадают в сохранение, поэтому проданная вещь остаётся знакомой.
void MarkEverythingSeen(CPlayer &player)
{
    CGSVariableSet &vars = player.party.vars;
    for (POSITION pos = player.items.GetHeadPosition(); pos;)
        MarkSeen(vars, player.items.GetNext(pos));
    for (int i = 0; i < player.party.allWagonItems.GetSize(); ++i)
        MarkSeen(vars, player.party.allWagonItems[i]);
    for (int i = 0; i < player.party.people.GetSize(); ++i)
    {
        CPersonage &person = player.party.people[i];
        for (int k = 0; k < person.weapons.GetSize(); ++k)
            MarkSeen(vars, person.weapons[k]);
        for (int k = 0; k < person.armors.GetSize(); ++k)
            MarkSeen(vars, person.armors[k]);
    }
    CUnitPtrHashIterator units;
    for (CUnit *unit = units.GetFirst(&player.unitsUnderControl); unit; unit = units.GetNext())
    {
        for (int k = 0; k < int(QI_MAX_WEAPONS); ++k)
            MarkSeen(vars, unit->GetQWeapon(k));
        for (int k = 0; k < int(RPG_NUM_ARMOR_TYPES); ++k)
            MarkSeen(vars, unit->GetQArmor(k));
    }
}

LootRules::Piece PieceOf(CGSVariableSet &vars, CItem *item)
{
    LootRules::Piece piece;
    const DWORD material = item->GetMaterial();
    if (material < DWORD(theItemDatabase.materials.GetNumEntries()))
        piece.material = Lower(theItemDatabase.materials.GetEntry(int(material))->szName.GetString());
    const auto type = item->GetTypeID();
    if (type == ITID_ITEM_LOOT && static_cast<CItemLoot *>(item)->GetLootType() == IDBLIT_MATERIAL)
    {
        piece.units = Max(1, item->GetCount());
        piece.limited = !piece.material.empty();
    }
    else if (type == ITID_ITEM_WEAPON || type == ITID_ITEM_ARMOR)
    {
        const SIDBItemGeneralShape *shape = item->GetShapeEntry();
        piece.form = Lower(shape->szName.GetString());
        piece.units = int(shape->dwComponents);
        piece.limited = shape->IsDeconstructable() && piece.units > 0 && !piece.material.empty();
        piece.known = vars.GetVar(SeenMarker(piece.form).c_str()) != 0;
    }
    return piece;
}
// Вещь снята с убитого, поэтому побита. Сломанной она не выпадает никогда.
void Wear(CItem *item, float quality)
{
    const float full = item->GetMaxHP(), left = Max(full * quality, Min(full, 1.01f));
    item->ApplyDamage((item->GetHP() - left) * Max(1, item->GetCount()));
}
} // namespace

void StartLootRolls(CGSVariableSet &vars)
{
    vars.SetVar(kSeed, float(std::random_device{}() % 0xffffffu + 1)); // такое целое float хранит точно
}

int LootRoll(CUnit &unit)
{
    CPlayer *player = theWorldServer.GetPlayer(0);
    if (!player)
        return 0;
    CGSVariableSet &vars = player->party.vars;
    const std::string marker = LootedMarker(*player, unit);
    return LootRules::Roll(std::to_string(int(vars.GetVar(kSeed))) + "|" + marker + "|" + std::to_string(int(vars.GetVar(marker.c_str()))));
}

void MarkLooted(CUnit &unit)
{
    CPlayer *player = theWorldServer.GetPlayer(0);
    if (!player)
        return;
    const std::string marker = LootedMarker(*player, unit);
    player->party.vars.SetVar(marker.c_str(), player->party.vars.GetVar(marker.c_str()) + 1);
}

int BodyCoins(const SUDBUnitPrototype &prototype, int roll)
{
    LootRules::Stream stream(roll, LootRules::Purpose::Coins);
    const auto &common = prototype.ulCommon;
    const float share = stream.Share();
    int coins = MINT(common.fpPriceMin);
    if (common.fpPriceMax > common.fpPriceMin)
        coins = int(common.fpPriceMin + (common.fpPriceMax - common.fpPriceMin) * share);
    if (float(1 + stream(100)) > common.fpProbability)
        coins = 0;
    // В моде долю давали «Ловкость рук» и ловкость, теперь она одна для всех: ползунок «Монеты с тел».
    return Max(0, coins + LootRules::Coins(prototype.ulRare.fpPriceMin, prototype.ulRare.fpPriceMax, NewCombat::Current().bodyCoins));
}

int DropLoot(CItemManager &manager, const SUDBUnitPrototype &prototype, int roll, CList<CItem *, CItem *> &allItems, CList<CItem *, CItem *> &newItems)
{
    const auto give = [&](CItem *item) {
        allItems.AddTail(item);
        newItems.AddTail(item);
    };
    std::vector<CItem *> items;
    for (const auto &drop : prototype.szDrops)
    {
        CItem *item = manager.CreateItem(drop);
        if (!item)
            continue;
        item->AddRef();
        items.push_back(item);
    }
    const auto *mod = ModRuntime::Current();
    CPlayer *player = theWorldServer.GetPlayer(0);
    const auto settings = NewCombat::Current();
    const int ownNorm = mod && player ? mod->LootNorm(prototype.GetCode()) : 0;
    const int norm = LootRules::Scaled(ownNorm, settings.lootNorm);
    // Износ не зависит от нормы, но враг с нулевой нормой в данных отдаёт всё ровно как в моде.
    LootRules::Stream wear(roll, LootRules::Purpose::Wear);
    if (ownNorm > 0)
        for (CItem *item : items)
        {
            const float share = wear.Share();
            if (item->GetTypeID() == ITID_ITEM_WEAPON || item->GetTypeID() == ITID_ITEM_ARMOR)
                Wear(item, LootRules::Quality(settings.lootQuality, share));
        }
    if (norm <= 0 || items.empty())
    {
        for (CItem *item : items)
            give(item);
        return int(items.size());
    }

    CGSVariableSet &vars = player->party.vars;
    MarkEverythingSeen(*player);
    std::vector<LootRules::Piece> pieces;
    for (CItem *item : items)
        pieces.push_back(PieceOf(vars, item));
    const auto loot = LootRules::Choose(pieces, {norm, int(vars.GetVar(kDebt)), settings.lootDebt},
                                        LootRules::Stream(roll, LootRules::Purpose::Items));
    vars.SetVar(kDebt, float(loot.debt));
    int given = 0;
    std::string names;
    for (int i : loot.whole)
    {
        give(items[i]);
        MarkSeen(vars, items[i]);
        items[i] = nullptr;
        names += (pieces[i].Gear() ? pieces[i].form + "." + pieces[i].material : "other") + ";";
        ++given;
    }
    for (CItem *item : items)
        if (item)
            item->Release();
    for (const auto &entry : loot.materials)
    {
        const std::string name = MineralVeins::ItemName({"", 0, entry.first, entry.second});
        CItem *item = manager.CreateItem(name.c_str());
        if (!item)
            continue;
        item->AddRef();
        give(item);
        names += name + ";";
        ++given;
    }
    GameJournal::Event("WORLD", "loot_norm", "prototype=%s norm=%d debt=%d roll=%d listed=%zu given=%d items=%s", GameJournal::Quote(prototype.GetCode()).c_str(),
                       norm, loot.debt, roll, items.size(), given, GameJournal::Quote(names.c_str()).c_str());
    return given;
}
