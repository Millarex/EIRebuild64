#include "StdAfx.h"
#include "LootNorm.h"
#include "LootRules.h"
#include "WorldServer.h"
#include "../Combat/NewCombatSettings.h"
#include "../Diagnostics/GameJournal.h"
#include "../Items/ItemDatabase.h"
#include "../Items/ItemManager.h"
#include "../Modding/ModNativeCrtRandom.h"
#include "../Modding/ModPackage.h"
#include "../Modding/ModRuntime.h"
#include "../Players/Player.h"
#include "../Units/UnitDatabase.h"
#include "MineralVeins.h"

namespace
{
using MineralVeins::Lower;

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
} // namespace

int DropLoot(CItemManager &manager, const SUDBUnitPrototype &prototype, CList<CItem *, CItem *> &allItems, CList<CItem *, CItem *> &newItems)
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
    const int norm = mod && player ? LootRules::Scaled(mod->LootNorm(prototype.GetCode()), NewCombat::Current().lootNorm) : 0;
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
    const auto loot = LootRules::Choose(pieces, norm, ModNativeCrtRandom::Random);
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
    GameJournal::Event("WORLD", "loot_norm", "prototype=%s norm=%d listed=%zu given=%d items=%s", GameJournal::Quote(prototype.GetCode()).c_str(),
                       norm, items.size(), given, GameJournal::Quote(names.c_str()).c_str());
    return given;
}
