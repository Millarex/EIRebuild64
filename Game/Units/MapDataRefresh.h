#pragma once
// Правила команды refresh_map_data, без движка: что взять из свежих чисел базы, а что оставить у живого врага.
// Тесты: tests/unit/MapDataRefreshTests.cpp. Описание: docs/testing/refresh-map-data.md.
#include <algorithm>
#include <cmath>
#include <iterator>

namespace MapDataRefresh {

template<class T> void Take(T& live, const T& fresh, bool& changed)
{
    if (live == fresh) return;
    live = fresh;
    changed = true;
}

// Числа, которые задаёт префаб врага, а скрипты карт не меняют. Навыки, ману, силу и опыт не трогаем: их скрипт мог подарить.
// Урон, крит, опыт за убийство и норму добычи игра и так берёт из текущих данных.
template<class Stats> bool TakeNumbers(Stats& live, const Stats& fresh)
{
    bool changed = false;
    Take(live.fpNAWRange, fresh.fpNAWRange, changed);
    Take(live.fpNAWToHit, fresh.fpNAWToHit, changed);
    Take(live.fpNAWToHitRandom, fresh.fpNAWToHitRandom, changed);
    Take(live.fpNAWParry, fresh.fpNAWParry, changed);
    Take(live.fpNAWWeight, fresh.fpNAWWeight, changed);
    Take(live.fpNAWDamageMin, fresh.fpNAWDamageMin, changed);
    Take(live.fpNAWDamageRnd, fresh.fpNAWDamageRnd, changed);
    Take(live.fpNAWActionPoints, fresh.fpNAWActionPoints, changed);
    Take(live.rpgNAWWeaponType, fresh.rpgNAWWeaponType, changed);
    Take(live.move.fpBaseValue, fresh.move.fpBaseValue, changed);
    Take(live.fpPeripheral, fresh.fpPeripheral, changed);
    for (size_t i = 0; i < std::size(live.senses); ++i) {
        Take(live.senses[i].fpBaseValue, fresh.senses[i].fpBaseValue, changed);
        Take(live.percepts[i].fpBaseValue, fresh.percepts[i].fpBaseValue, changed);
    }
    return changed;
}

// Броню из префаба не копируем: пересчёт (ModStats::Armor) сам складывает природную из текущей базы с надетой.
// Остаётся узнать, изменилась ли она после него.
template<class Common> bool SameArmor(const Common& before, const Common& after)
{
    for (size_t i = 0; i < std::size(before.psAbsorbtions); ++i)
        if (before.psAbsorbtions[i].fpBaseValue != after.psAbsorbtions[i].fpBaseValue) return false;
    return true;
}

enum class Health { Same, Changed, Refused };

// Новый запас здоровья при той же доле ран. Врага, у которого осталось бы меньше единицы, не трогаем: команда никого не убивает.
// После неё нужен полный пересчёт, он раздаёт запас по частям тела и срезает полные части до нового предела.
template<class Stats> Health TakeHealth(Stats& live, float current, float freshBase, int unusedState)
{
    if (live.fBaseHP == freshBase) return Health::Same;
    if (!(live.fBaseHP > 0) || !(freshBase > 0) || !std::isfinite(freshBase / live.fBaseHP)) return Health::Refused;
    const float ratio = freshBase / live.fBaseHP;
    if (current * ratio < 1) return Health::Refused;
    for (auto& part : live.hls) {
        if (int(part.state) == unusedState) continue;
        const bool whole = part.fpHP >= part.fpMaxHP;
        part.fpMaxHP *= ratio;
        part.fpHP = whole ? part.fpMaxHP * 1.01f : part.fpHP * ratio; // запас на округление, чтобы целый остался целым
        part.fpSurgeon *= ratio;
    }
    live.fBaseHP = freshBase;
    return Health::Changed;
}

struct Result {
    bool ready = false;                    // есть карта, на которой можно обновлять
    int updated = 0, same = 0, failed = 0;
    int equipment = 0;                     // из обновлённых: сменились вещи или заклинания
    int dead = 0, party = 0;               // не трогали
};

} // namespace MapDataRefresh
