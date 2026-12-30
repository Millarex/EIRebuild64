#pragma once
// Надбавки сложности в одном месте. Нормальная сложность это ноль: числа вещей и врагов действуют как записаны (решение пользователя 28.12.2026).
// Уровни как в GeneralSettings: 0 сложная, 1 нормальная, 2 лёгкая.
namespace Difficulty {

constexpr int kNormal = 1;

// На сколько уровней игра легче нормальной: -1, 0 или 1. Это же число видит Lua мода в GetDifficulty.
inline int Easier(int level) { return level - kNormal; }
// Урон отряда, и оружием, и магией: 25% за уровень.
inline float HeroDamage(int level) { return 1 + Easier(level) * .25f; }
// Здоровье отряда считается от сложной: 25% нормальной входят в основу героя.
inline float HeroHealth(int level) { return 1 + level * .25f; }

} // namespace Difficulty
