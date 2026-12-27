#pragma once
// Норма добычи с врагов: материала с тела выпадает ограниченно, отдают его в основном целыми вещами.
// Правила без движка, проверка: tests/unit/LootRulesTests.cpp. Как устроено: docs/engine/loot-norm.md.
#include <algorithm>
#include <cmath>
#include <cstdint>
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
    int debt = 0;                                       // сколько единиц отряд должен после этого тела
};

// Обсидиан и малахит идут в норме за три единицы.
inline int Weight(const std::string& material) { return material == "malachite" || material == "jadeite" ? 3 : 1; }
inline int Cost(const Piece& piece) { return piece.units * Weight(piece.material); }

// percent: ползунок F10. Ноль нормы или ползунка: выпадает всё, как в моде.
inline int Scaled(int norm, float percent)
{
    return norm <= 0 || percent <= 0 ? 0 : (std::max)(1, int(std::lround(norm * percent * .01f)));
}

// Постоянное число одного врага: одно прохождение, одно место, один и тот же результат обыска.
// Помещается во float без потерь, потому что переменные отряда хранятся так. Ноль значит «числа нет».
inline int Roll(const std::string& key)
{
    std::uint32_t hash = 2166136261u;
    for (const char symbol : key) hash = (hash ^ std::uint8_t(symbol)) * 16777619u;
    return (std::max)(1, int((hash ^ hash >> 24) & 0xffffffu));
}

// Случайные числа из постоянного. У вещей, износа и монет свои ряды, чтобы одно не сдвигало другое.
enum class Purpose : std::uint32_t { Items = 1, Wear, Coins };
class Stream {
    std::uint64_t state;

public:
    Stream(int roll, Purpose purpose) : state(std::uint64_t(std::uint32_t(roll)) << 8 | std::uint32_t(purpose)) {}
    std::uint32_t Next()
    {
        std::uint64_t value = state += 0x9e3779b97f4a7c15ull; // splitmix64
        value = (value ^ value >> 30) * 0xbf58476d1ce4e5b9ull;
        value = (value ^ value >> 27) * 0x94d049bb133111ebull;
        return std::uint32_t((value ^ value >> 31) >> 32);
    }
    int operator()(int count) { return int(Next() % std::uint32_t(count)); } // от 0 до count-1
    float Share() { return float(Next() >> 8) / 16777216.f; }                 // от 0 до 1
};

struct Rule {
    int norm = 0;           // сколько единиц материала даёт тело
    int debt = 0;           // перерасход с прошлых тел
    float debtShare = 100;  // какая часть перерасхода идёт в долг, процент
};

// random(n): целое от 0 до n-1.
// Норма набирается целыми вещами, сначала незнакомыми, остаток идёт россыпью. Если незнакомые дороже нормы,
// одна всё равно достаётся, а перерасход отдают следующие враги в снаряжении. Звери долг не платят.
template <class Random>
Loot Choose(const std::vector<Piece>& pieces, const Rule& rule, Random random)
{
    Loot loot;
    loot.debt = rule.debt;
    if (rule.norm <= 0) {
        for (int i = 0; i < int(pieces.size()); ++i) loot.whole.push_back(i);
        return loot;
    }
    // Порядок не зависит от того, что отряд уже видел: иначе одна находка меняла бы всё остальное.
    std::vector<int> gear;
    for (int i = 0; i < int(pieces.size()); ++i)
        if (pieces[i].limited && pieces[i].Gear()) gear.push_back(i);
    for (int i = int(gear.size()) - 1; i > 0; --i) std::swap(gear[i], gear[random(i + 1)]);

    int left = rule.norm;
    if (!gear.empty()) {
        const int paid = (std::min)((std::max)(0, rule.debt), rule.norm - 1); // хотя бы единицу тело даёт всегда
        left -= paid;
        loot.debt -= paid;
    }
    std::vector<bool> taken(pieces.size(), false);
    const auto fresh = [&](int i) {
        return !pieces[i].known && std::none_of(gear.begin(), gear.end(), [&](int k) { return taken[k] && pieces[k].form == pieces[i].form; });
    };
    const auto take = [&](int i) {
        taken[i] = true;
        left -= Cost(pieces[i]);
    };
    bool found = false;
    for (int i : gear)
        if (fresh(i) && Cost(pieces[i]) <= left) {
            take(i);
            found = true;
        }
    if (!found) {
        const auto dear = std::find_if(gear.begin(), gear.end(), fresh);
        if (dear != gear.end()) {
            take(*dear);
            loot.debt += int(std::lround(-left * rule.debtShare * .01f));
            left = 0;
        }
    }
    for (int i : gear)
        if (!taken[i] && Cost(pieces[i]) <= left) take(i);

    std::vector<std::string> pool; // по записи на каждую единицу материала
    for (int i = 0; i < int(pieces.size()); ++i) {
        if (!pieces[i].limited || taken[i]) loot.whole.push_back(i);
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

// Доля прочности вещи с тела. average: ползунок F10, разброс до 20 пунктов в обе стороны, сотня: как новая.
inline float Quality(float average, float share)
{
    const float centre = (std::max)(1.f, (std::min)(100.f, average));
    const float spread = (std::min)(20.f, (std::min)(centre, 100.f - centre));
    return (centre + spread * (2 * share - 1)) * .01f;
}

// Монеты с тела: твёрдая доля между наименьшим и наибольшим, навык и ловкость больше не нужны.
inline int Coins(float low, float high, float percent)
{
    return int(low + (std::max)(0.f, high - low) * (std::max)(0.f, percent) * .01f);
}

} // namespace LootRules
