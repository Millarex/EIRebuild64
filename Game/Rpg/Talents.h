#pragma once
// Новая прокачка героя: три специализации и восемнадцать умений. Без движка, проверяется tests/unit/TalentTests.cpp.
// Правила и числа описаны в docs/specs/024-progression.md, сами числа лежат в NewCombat::Settings (F10, «Бой»).
// Старые умения мода (cPerks) остались врагам и спутникам, их порядок и действие не менялись.
#include "../Combat/NewCombat.h"
#include <cstdio>
#include <iterator>
#include <istream>
#include <limits>
#include <stdexcept>
#include <string>

namespace Talents {

// Порядок пишется в сохранение: новые только в конец.
enum Id {
    Strength, Dexterity, Intelligence, SpecCount,
    Riposte = SpecCount, Reap, Bell, Rage,                  // Зуб за зуб, Жатва, Колокольный звон, Кровавый раж
    Surgeon, Assassin, Moment,                              // Хирург, Убийца, Лови момент
    Weave, Fire, Water, Air, Source,                        // Мастер посоха, Огонь, Вода, Молния, Исток
    Hunter, SecondSkin, Ambidexter, IronWill, BladeMagic,   // Глаза хищника, Вторая кожа, Амбидекстр, Железная воля, Меч и магия
    SteadyHand,                                             // Твёрдая рука
    Count
};
constexpr int kLevels = 3;
constexpr int kWorking = 1; // уровни выше показаны с ценой, но пока не продаются

enum class Need { One, Any, All }; // ветка, любая из двух, обе

struct Info {
    const char* name;     // UTF-8
    Need need;
    Id first, second;     // специализации
    const char* glyph;    // картинка в шрифте игры, байт CP1251
    int icon;             // или owned::CombatIcon, если glyph пуст
    const char* next;     // что даст второй уровень
};

// Номера owned::CombatIcon (combat_icons.h), сверяются тестом.
constexpr int kIconMiss = 0, kIconArmor = 1, kIconArrow = 7, kIconBack = 9, kIconFull = 18, kIconEmpty = 19, kIconSource = 20, kIconHands = 21, kIconBladeMagic = 22;

inline const Info& Of(int id)
{
    static const Info table[Count] = {
        {u8"Сила", Need::One, Strength, Strength, "\x92", -1, u8"экспертное умение"},
        {u8"Ловкость", Need::One, Dexterity, Dexterity, "\x94", -1, u8"экспертное умение"},
        {u8"Разум", Need::One, Intelligence, Intelligence, "\x8b", -1, u8"экспертное умение"},
        {u8"Зуб за зуб", Need::One, Strength, Strength, "\x82", -1, u8"на 75%"},
        {u8"Жатва", Need::One, Strength, Strength, "\x87", -1, u8"два соседа"},
        {u8"Колокольный звон", Need::One, Strength, Strength, "\x95", -1, u8"дольше"},
        {u8"Кровавый раж", Need::One, Strength, Strength, "\x91", -1, u8"8 секунд"},
        {u8"Хирург", Need::One, Dexterity, Dexterity, "\x84", -1, ""},
        {u8"Убийца", Need::One, Dexterity, Dexterity, "", kIconBack, u8"любое одноручное"},
        {u8"Лови момент", Need::One, Dexterity, Dexterity, "", kIconMiss, u8"на 45%"},
        {u8"Мастер посоха", Need::One, Intelligence, Intelligence, "\x9b", -1, u8"на 20%"},
        {u8"Огонь", Need::One, Intelligence, Intelligence, "\xb5", -1, ""},
        {u8"Вода", Need::One, Intelligence, Intelligence, "\xb6", -1, ""},
        {u8"Молния", Need::One, Intelligence, Intelligence, "\xb7", -1, ""},
        {u8"Исток", Need::One, Intelligence, Intelligence, "", kIconSource, u8"на 15%"},
        {u8"Глаза хищника", Need::Any, Dexterity, Intelligence, "\x93", -1, u8"на 5 м"},
        {u8"Вторая кожа", Need::All, Strength, Dexterity, "", kIconArmor, u8"доспех шумит тише"},
        {u8"Амбидекстр", Need::All, Dexterity, Strength, "", kIconHands, u8"ответ в полную силу"},
        {u8"Железная воля", Need::All, Strength, Intelligence, "\x85", -1, u8"урон меньше на треть"},
        {u8"Меч и магия", Need::All, Dexterity, Intelligence, "", kIconBladeMagic, u8"на 45%"},
        {u8"Твёрдая рука", Need::One, Dexterity, Dexterity, "", kIconArrow, ""},
    };
    return table[id];
}

// Экспертные умения, по одному на стиль. Откроются со второй ступенью специализации, пока их только показывают:
// ни покупки, ни действия, в сохранение не пишутся.
struct Expert { const char* name; Id first, second; const char* text; };
inline constexpr Expert kExperts[] = {
    {u8"Колосс", Strength, Strength, u8"Сверхтяжёлый доспех не замедляет. Вас не сбить с ног и не парализовать."},
    {u8"Жнец", Dexterity, Dexterity, u8"Убили из скрытности: остальные не видят вас ещё 5 секунд, и следующий удар снова внезапный."},
    {u8"Эхо", Intelligence, Intelligence, u8"Каждое третье заклинание повторяется само и бесплатно."},
    {u8"Клинок стихии", Strength, Intelligence, u8"Удар оружием сам выпускает заклинание из вашей первой ячейки. Откат большой."},
};
constexpr int kExpertCount = int(std::size(kExperts));

inline bool Valid(int id) { return id >= 0 && id < Count; }
inline bool IsSpec(int id) { return id >= 0 && id < SpecCount; }
inline bool Hybrid(int id) { return Of(id).need != Need::One; }

template <class Stats> int Level(const Stats& stats, int id) { return stats.cTalents[id]; }
template <class Stats> bool Has(const Stats& stats, int id) { return stats.cTalents[id] > 0; }

// Специализация открывает свои умения, гибриду нужна одна из двух или обе.
template <class Stats> bool Open(const Stats& stats, int id)
{
    const Info& info = Of(id);
    if (IsSpec(id)) return true;
    const bool first = Has(stats, info.first), second = Has(stats, info.second);
    return info.need == Need::Any ? first || second : first && second;
}

// Специализация, которой не хватает; -1, если умение открыто.
template <class Stats> int Missing(const Stats& stats, int id)
{
    if (Open(stats, id)) return -1;
    return Has(stats, Of(id).first) ? Of(id).second : Of(id).first;
}

// ---------------------------------------------------------------- цены

template <class Stats> int SpecsBought(const Stats& stats)
{
    int count = 0;
    for (int id = 0; id < SpecCount; ++id) count += Has(stats, id);
    return count;
}
// Специализации в лесенку цен не входят.
template <class Stats> int SkillsBought(const Stats& stats)
{
    int count = 0;
    for (int id = SpecCount; id < Count; ++id) count += Has(stats, id);
    return count;
}
template<class Stats> float Capacity(const Stats& stats, const NewCombat::Settings& s)
{
    return NewCombat::Concentration(stats.fpExperience, stats.psIntelligence.fpEffectiveValue,
        Has(stats, Source) ? 1 + .01f * s.sourceBonus : 1);
}

struct PriceTable {
    int specializations[2], skills[6], upgrades[2];
};

inline PriceTable ReadPrices(std::istream& input)
{
    PriceTable prices{};
    const auto read = [&](const char* key, auto& values) {
        std::string name;
        if (!(input >> name) || name != key) throw std::runtime_error(std::string("Invalid talent-prices.txt section: ") + key);
        for (int& price : values)
            if (!(input >> price) || price <= 0) throw std::runtime_error(std::string("Invalid talent-prices.txt price: ") + key);
    };
    read("specializations", prices.specializations);
    read("skills", prices.skills);
    read("upgrades", prices.upgrades);
    input >> std::ws;
    if (!input.eof() || prices.skills[std::size(prices.skills) - 1] > (std::numeric_limits<int>::max)() >> 16)
        throw std::runtime_error("Invalid talent-prices.txt: extra data or price overflow");
    return prices;
}

const PriceTable& Prices();
inline int SpecPrice(int bought) { return Prices().specializations[bought > 0 ? 1 : 0]; }
// Цена умения, когда bought уже куплено: шесть своих чисел, дальше вдвое.
inline int SkillPrice(int bought)
{
    const auto& ladder = Prices().skills;
    const int last = int(std::size(ladder)) - 1;
    if (bought <= last) return ladder[(std::max)(0, bought)];
    return ladder[last] << (std::min)(bought - last, 16);
}
// Цена следующего уровня, 0: выше некуда. Для ступеней специализации своя цена ещё не решена, взята цена умений.
template <class Stats> int Price(const Stats& stats, int id)
{
    const int level = Level(stats, id);
    if (level == 0) return IsSpec(id) ? SpecPrice(SpecsBought(stats)) : SkillPrice(SkillsBought(stats));
    return level >= 1 && level < kLevels ? Prices().upgrades[level - 1] : 0;
}
template <class Stats> bool CanBuy(const Stats& stats, int id, float freeExperience)
{
    if (!Valid(id) || Level(stats, id) >= kWorking || !Open(stats, id)) return false;
    const int price = Price(stats, id);
    return price > 0 && float(price) <= freeExperience;
}

// ---------------------------------------------------------------- хранение

// Специализация даёт +1 к своей характеристике. Меняется основное значение, остальное досчитает мод.
template <class Stats> void Set(Stats& stats, int id, int level)
{
    const int step = (level > 0) - (stats.cTalents[id] > 0);
    if (id == Strength) stats.psStrength.fpBaseValue += step;
    else if (id == Dexterity) stats.psDexterity.fpBaseValue += step;
    else if (id == Intelligence) stats.psIntelligence.fpBaseValue += step;
    stats.cTalents[id] = static_cast<unsigned char>(level);
}
template <class Stats, class Levels> void Assign(Stats& stats, const Levels& levels)
{
    for (int id = 0; id < Count; ++id) Set(stats, id, levels[id]);
}
template <class Stats> bool Buy(Stats& stats, int id, float freeExperience)
{
    if (!CanBuy(stats, id, freeExperience)) return false;
    stats.fSpentExp += float(Price(stats, id));
    Set(stats, id, Level(stats, id) + 1);
    return true;
}

// ---------------------------------------------------------------- тексты карточки, UTF-8

inline std::string Text(const char* format, double first = 0, double second = 0)
{
    char text[400];
    std::snprintf(text, sizeof(text), format, first, second);
    return text;
}
// Короткое описание с нынешними числами из F10.
inline std::string Describe(int id, const NewCombat::Settings& s)
{
    switch (id) {
    case Strength: return u8"Сила +1. Открывает умения Силы.";
    case Dexterity: return u8"Ловкость +1. Открывает умения Ловкости.";
    case Intelligence: return u8"Разум +1. Открывает умения Разума.";
    case Riposte: return Text(u8"Отбили удар щитом или оружием: ваш следующий бьёт сильнее на %.0f%%.", s.riposteDamage);
    case Reap: return Text(u8"Двуручное задевает соседа. Он получает %.0f%% урона, который прошёл по первому.", s.reapShare);
    case Bell: return Text(u8"Дробящее попало в голову: враг оглушён на %.0f сек, даже если шлем всё поглотил. Одного врага не чаще раза в %.0f сек.", s.bellSeconds, s.bellPause);
    case Rage: return Text(u8"Убили врага: %.0f сек удары и чтение быстрее на %.0f%%.", s.rageSeconds, s.rageSpeed);
    case Surgeon: return Text(u8"Только ближний бой. Ваши раны на руках и ногах действуют на %.0f%% сильнее: враг медленнее бегает, бьёт и читает.", s.surgeonDepth);
    case Assassin: return Text(u8"Кинжал из скрытности бьёт сильнее на %.0f%%.", s.assassinDamage);
    case Moment: return Text(u8"Враг ударил вскользь или вы парировали удар: следующее действие быстрее на %.0f%%.", s.momentSpeed);
    case Weave: return Text(u8"Обычные удары посохом быстрее на %.0f%%.", s.weaveSpeed);
    case Fire: return Text(u8"Плетение при ручном чтении чар огня +%.0f.", s.elementSkill);
    case Water: return Text(u8"Плетение при ручном чтении чар воды +%.0f.", s.elementSkill);
    case Air: return Text(u8"Плетение при ручном чтении чар молнии +%.0f.", s.elementSkill);
    case Source: return Text(u8"Концентрации больше на %.0f%%.", s.sourceBonus);
    case Hunter: return Text(u8"Видите и достаёте выстрелом или заклинанием на %.0f м дальше, ночью тоже.", s.hunterRange);
    case SecondSkin: return Text(u8"Доспех на ступень легче: весит меньше на %.0f%% и меньше мешает уворачиваться.", s.skinWeight);
    case Ambidexter: return Text(u8"Два оружия требуют лишних %.0f навыка вместо %.0f. ", s.ambidexterMastery, s.pairMastery) +
        Text(u8"Парировали удар: вторая рука сразу отвечает в %.0f%% силы.", s.replyDamage);
    case IronWill: return Text(u8"Пока читаете, урон по вам меньше на %.0f%%. ", s.willGuard) +
        Text(u8"Каждый пропущенный удар удешевляет это заклинание на %.0f%%, но не больше чем на %.0f%%.", s.willDiscount, s.willDiscountMax);
    case SteadyHand: return u8"Лук и арбалет. Прицельная стрела, которая вышла скользящей, остаётся там, куда вы целились. Без умения она уходит в корпус.";
    case BladeMagic: return Text(u8"После внезапной атаки в ближнем бою следующее заклинание читается быстрее на %.0f%%.", s.ambushCast);
    }
    return {};
}
// «Сила + Ловкость», «Ловкость или Разум», «Специализация».
inline std::string Branch(int id)
{
    if (IsSpec(id)) return u8"Специализация";
    const Info& info = Of(id);
    if (info.need == Need::One) return Of(info.first).name;
    return std::string(Of(info.first).name) + (info.need == Need::Any ? u8" или " : " + ") + Of(info.second).name;
}
// 80000 -> «80 000»
inline std::string Spaced(int value)
{
    std::string text = std::to_string(value);
    for (int at = int(text.size()) - 3; at > 0; at -= 3) text.insert(std::size_t(at), " ");
    return text;
}
// На кнопке не больше четырёх знаков: 8000, 16k, 128k, 3.5m, 524m. Полная цена в карточке.
inline std::string Short(int value)
{
    if (value < 10000) return std::to_string(value);
    if (value < 1000000) return std::to_string(value / 1000) + "k";
    const int tenths = value < 10000000 ? value / 100000 % 10 : 0;
    return std::to_string(value / 1000000) + (tenths ? "." + std::to_string(tenths) : "") + "m";
}

} // namespace Talents
