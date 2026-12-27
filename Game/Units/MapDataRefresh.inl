// Команда refresh_map_data: живые враги текущей карты получают числа из загруженной базы. Included only by ModPackage.cpp.
#include "MapDataRefresh.h"

namespace {
enum class RefreshedUnit { Same, Updated, Failed };

RefreshedUnit RefreshUnit(CUnit& unit, CUnitServer& server, CMapObjectManager& units, CItemManager& items, int& equipment)
{
    const SUDBUnitPrototype* prototype = unit.GetPrototype();
    if (!prototype) return RefreshedUnit::Failed;
    // Вещи сверяет то же правило, что после загрузки, только износ остаётся, а украденное не возвращается.
    ModNpcMigration::Counts gear;
    ModNpcMigration::Migrate(&unit, &items, gear, true);
    equipment += gear.updated;

    SRPGUnitStats& stats = *server.GetRPGStats();
    SRPGCommonStats& common = *server.GetMapObjectServer()->GetRPGStats();
    const SRPGUnitStats oldStats = stats;
    const SRPGCommonStats oldCommon = common;
    MapDataRefresh::Health health = MapDataRefresh::Health::Same;
    bool numbers = false, armor = false;
    try {
        SRPGCommonStats freshCommon = {};
        SRPGUnitStats fresh = {};
        if (!units.SetupStats(&freshCommon, &fresh, prototype->szName)) return RefreshedUnit::Failed;
        health = MapDataRefresh::TakeHealth(stats, common.ssHP.fpCurrent, fresh.fBaseHP, RPGALS_NOTUSED);
        numbers = MapDataRefresh::TakeNumbers(stats, fresh);
        armor = MapDataRefresh::TakeArmor(common, freshCommon);
        if (health == MapDataRefresh::Health::Changed || numbers || armor) {
            server.RecalcRPGStats(false);
            unit.RecalcAIParams();
        }
    } catch (const std::exception& error) {
        stats = oldStats;
        common = oldCommon;
        GameJournal::Event("WORLD", "refresh_failed", "unit=%d prototype=%s error=%s", unit.GetID(),
            GameJournal::Quote(prototype->szName).c_str(), GameJournal::Quote(error.what()).c_str());
        return RefreshedUnit::Failed;
    }
    if (health == MapDataRefresh::Health::Refused || gear.failed > 0)
        GameJournal::Event("WORLD", "refresh_failed", "unit=%d prototype=%s hp=%.5g/%.5g gear_failed=%d", unit.GetID(),
            GameJournal::Quote(prototype->szName).c_str(), double(oldCommon.ssHP.fpCurrent), double(oldCommon.ssHP.fpMax), gear.failed);
    const bool changed = health == MapDataRefresh::Health::Changed || numbers || armor || gear.updated > 0;
    if (changed)
        GameJournal::Event("WORLD", "refresh_unit", "unit=%d prototype=%s hp=%.5g/%.5g>%.5g/%.5g attack=%.4g>%.4g defense=%.4g>%.4g armor=%d gear=%d", unit.GetID(),
            GameJournal::Quote(prototype->szName).c_str(), double(oldCommon.ssHP.fpCurrent), double(oldCommon.ssHP.fpMax), double(common.ssHP.fpCurrent),
            double(common.ssHP.fpMax), double(oldStats.fpNAWToHit), double(stats.fpNAWToHit), double(oldStats.fpNAWParry), double(stats.fpNAWParry), armor ? 1 : 0, gear.updated);
    if (health == MapDataRefresh::Health::Refused || gear.failed > 0) return RefreshedUnit::Failed;
    return changed ? RefreshedUnit::Updated : RefreshedUnit::Same;
}
}

MapDataRefresh::Result CModPackage::RefreshMapData()
{
    MapDataRefresh::Result result;
    const bool onMap = theWorldServer.curInterface == IFACE_MISSION || theWorldServer.curInterface == IFACE_BASE;
    auto* units = static_cast<CMapObjectManager*>(theWorldServer.GetMapObjectManager());
    CItemManager* items = theWorldServer.GetItemManager();
    CPlayer* player = theWorldServer.GetPlayerManager() ? theWorldServer.GetPlayer(0) : nullptr;
    auto* playerServer = player ? dynamic_cast<CPlayerServer*>(player->GetPlayerSpecific()) : nullptr;
    if (!onMap || !theWorldServer.IsMapLoaded() || !units || !items || !playerServer) return result;
    result.ready = true;
    SyncRuntimeState();

    // Смена вещей может добавлять объекты, поэтому список врагов собираем заранее.
    std::vector<int> ids;
    CMapObjPtrHashIterator iterator;
    for (CMapObject* object = iterator.GetFirst(&theWorldServer.dynamicObjs); object; object = iterator.GetNext())
        if (object->WhoAmI() == HPC_UNIT) ids.push_back(object->GetID());
    for (const int id : ids) {
        CUnit* unit = theWorldServer.GetUnit(id);
        CUnitServer* server = AuthoritativeServer(unit);
        if (!server) continue;
        if (unit->IsDead()) { ++result.dead; continue; }
        // Отряд, спутники, приручённые и герои, которых скрипт на время забрал из отряда.
        if (unit->GetOwner() || IsIDofPersonage(id)) { ++result.party; continue; }
        switch (RefreshUnit(*unit, *server, *units, *items, result.equipment)) {
        case RefreshedUnit::Updated: ++result.updated; break;
        case RefreshedUnit::Failed: ++result.failed; break;
        case RefreshedUnit::Same: ++result.same; break;
        }
    }
    // Метка уходит в сохранение: по журналу видно, что бои шли не на чистой новой игре.
    playerServer->SetVarMax(kRefreshedSave, 1);
    GameJournal::Event("WORLD", "refresh_map_data", "zone=%s updated=%d gear=%d same=%d failed=%d dead=%d party=%d refreshed_save=1",
        GameJournal::Quote(player->party.szCurrentZone).c_str(), result.updated, result.equipment, result.same, result.failed, result.dead, result.party);
    return result;
}
