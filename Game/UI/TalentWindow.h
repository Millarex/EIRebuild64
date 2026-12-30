#pragma once
// Правая рамка окна «Навыки/Заклинания»: что в какой строке и где она стоит. Без движка, проверяется
// tests/unit/TalentTests.cpp. Координаты поверхности окна (200,100)-(600,500), отсчёт от её угла.
#include "../Rpg/Talents.h"

namespace TalentWindow {

constexpr int kRowHeight = 15, kGap = 5, kTop = 35;
constexpr int kTitle = -1; // строка «На стыке веток»
inline constexpr int kRows[] = {
    Talents::Strength, Talents::Riposte, Talents::Reap, Talents::Bell, Talents::Rage,
    Talents::Dexterity, Talents::Surgeon, Talents::Assassin, Talents::Moment, Talents::SteadyHand,
    Talents::Intelligence, Talents::Weave, Talents::Fire, Talents::Water, Talents::Air, Talents::Source,
    kTitle, Talents::Hunter, Talents::SecondSkin, Talents::Ambidexter, Talents::IronWill, Talents::BladeMagic,
};
constexpr int kRowCount = int(std::size(kRows));

// Столбцы: значок и имя ветки, значок и имя умения, три ромба, правый край строки, кнопка с ценой.
constexpr int kBranchIcon = 201, kBranchName = 214, kSkillIcon = 206, kSkillName = 219;
constexpr int kPips = 328, kPipStep = 7, kPrice = 380;
constexpr int kButtonLeft = 350, kButtonRight = 394; // цена по середине, рамка окна на 400

inline bool StartsGroup(int row) { return row > 0 && (kRows[row] == kTitle || Talents::IsSpec(kRows[row])); }
inline int Top(int row)
{
    int top = kTop;
    for (int i = 1; i <= row; ++i) top += kRowHeight + (StartsGroup(i) ? kGap : 0);
    return top;
}
// Умение строки, -1: заголовок или пусто.
inline int TalentAt(int row) { return row >= 0 && row < kRowCount ? kRows[row] : -1; }

// Экспертные умения: левая рамка под ценами, в строках прежнего списка «Изученные», их места под мышью уже есть.
constexpr int kExpertTitle = 4, kExpertFirst = 5, kLeftRows = 10; // строк слева 10 или 14
constexpr int kExpertIcon = 15, kExpertName = 28;
// Номер эксперта в строке левого списка, -1: не он.
inline int ExpertAt(int row)
{
    return row >= kExpertFirst && row < kExpertFirst + Talents::kExpertCount ? row - kExpertFirst : -1;
}

} // namespace TalentWindow
