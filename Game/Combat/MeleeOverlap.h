#pragma once
// Ближний бой, когда тела задевают друг друга. Без движка, проверяется tests/unit/CombatTests.cpp.

namespace MeleeOverlap {

// Доля суммы радиусов, на которую цель может зайти за границу тел, прежде чем бойцу надо отходить.
// Враг вырос от чар или герой встал из приседа: круги задели друг друга на полшага, стоять можно.
constexpr float kShallow = .25f;

// Круги задели друг друга неглубоко: бить с места, а не отворачиваться и отходить.
inline bool CanStay(float distance, float radii)
{
    return distance >= radii * (1 - kShallow);
}

} // namespace MeleeOverlap
