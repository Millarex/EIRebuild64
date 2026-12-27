#pragma once
// Норма добычи с врагов: материала с тела выпадает ограниченно, целой остаётся одна вещь.
// Правила без движка, проверка: tests/unit/LootRulesTests.cpp. Как устроено: docs/engine/loot-norm.md.
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace LootRules {

// Одна запись из добычи врага.
struct Piece {
    std::string form;      // форма вещи, у россыпи материала пустая
    std::string material;
    int units = 0;         // сколько материала в вещи или в россыпи
    bool limited = false;  // разборное оружие, доспех или россыпь; остальное норма не трогает
    bool known = false;    // такую форму отряд уже видел
    bool Gear() const { return !form.empty(); }
};

struct Loot {
    std::vector<int> whole;                             // номера записей, которые остаются как есть
    std::vector<std::pair<std::string, int>> materials; // остальное россыпью
};

// Обсидиан и малахит идут в норме за три единицы.
inline int Weight(const std::string& material) { return material == "malachite" || material == "jadeite" ? 3 : 1; }

// percent: ползунок F10. Ноль нормы или ползунка: выпадает всё, как в моде.
inline int Scaled(int norm, float percent)
{
    return norm <= 0 || percent <= 0 ? 0 : (std::max)(1, int(std::lround(norm * percent * .01f)));
}

// random(n): целое от 0 до n-1. Новая форма достаётся целой, даже если она дороже нормы:
// из неё получится чертёж, поэтому на материал тогда ничего не остаётся.
template <class Random>
Loot Choose(const std::vector<Piece>& pieces, int norm, Random random)
{
    Loot loot;
    if (norm <= 0) {
        for (int i = 0; i < int(pieces.size()); ++i) loot.whole.push_back(i);
        return loot;
    }
    std::vector<int> fresh, affordable;
    for (int i = 0; i < int(pieces.size()); ++i) {
        const Piece& piece = pieces[i];
        if (!piece.limited || !piece.Gear()) continue;
        if (!piece.known) fresh.push_back(i);
        else if (piece.units * Weight(piece.material) <= norm) affordable.push_back(i);
    }
    const auto& choice = fresh.empty() ? affordable : fresh;
    const int chosen = choice.empty() ? -1 : choice[random(int(choice.size()))];
    int left = norm - (chosen < 0 ? 0 : pieces[chosen].units * Weight(pieces[chosen].material));

    std::vector<std::string> pool; // по записи на каждую единицу материала
    for (int i = 0; i < int(pieces.size()); ++i) {
        if (!pieces[i].limited || i == chosen) loot.whole.push_back(i);
        else pool.insert(pool.end(), (std::max)(0, pieces[i].units), pieces[i].material);
    }
    while (left > 0 && !pool.empty()) {
        std::swap(pool[random(int(pool.size()))], pool.back());
        const std::string material = pool.back();
        pool.pop_back();
        if (Weight(material) > left) continue;
        left -= Weight(material);
        const auto same = std::find_if(loot.materials.begin(), loot.materials.end(), [&](const auto& entry) { return entry.first == material; });
        if (same == loot.materials.end()) loot.materials.emplace_back(material, 1);
        else ++same->second;
    }
    return loot;
}

// Монеты с тела: твёрдая доля между наименьшим и наибольшим, навык и ловкость больше не нужны.
inline int Coins(float low, float high, float percent)
{
    return int(low + (std::max)(0.f, high - low) * (std::max)(0.f, percent) * .01f);
}

} // namespace LootRules
