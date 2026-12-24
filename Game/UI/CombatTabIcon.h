#pragma once

// Crossed swords for the combat tab of the message panel, cut out of the game's own
// atlas battle00: the empty edges of the bag button and the sword of the stance button.
// x, y: offset from the centre of a 30x20 button, y down. u, v: pixels of the 1024x1024 atlas.
namespace CombatTabIcon {
struct Point { float x, y, u, v; };

inline constexpr Point kStone[] = {
    {-15.f, -10.f, 8.f, 427.f}, {0.f, -10.f, 43.f, 427.f}, {-15.f, 10.f, 8.f, 345.f}, {0.f, 10.f, 43.f, 345.f},
    {0.f, -10.f, 91.f, 427.f}, {15.f, -10.f, 126.f, 427.f}, {0.f, 10.f, 91.f, 345.f}, {15.f, 10.f, 126.f, 345.f}};
inline constexpr unsigned char kStoneFaces[] = {0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 6};

// The outline of the sword: pommel, grip, guard, blade. u, v only, the place follows from them.
inline constexpr float kSword[][2] = {
    {17.0f, 20.0f}, {24.5f, 14.0f}, {32.5f, 19.5f}, {23.5f, 28.5f},  // pommel
    {24.0f, 25.5f}, {29.5f, 19.5f}, {46.5f, 38.5f}, {39.5f, 44.5f},  // grip
    {25.0f, 55.0f}, {59.5f, 27.5f}, {65.0f, 34.5f}, {31.0f, 61.0f},  // guard
    {38.0f, 59.5f}, {60.0f, 39.5f}, {67.0f, 57.0f}, {50.0f, 70.0f},  // blade
    {75.5f, 68.0f}, {60.5f, 82.5f}, {91.5f, 73.5f}, {68.0f, 94.0f}, {93.0f, 98.5f}};
inline constexpr unsigned char kSwordFaces[] = {
    0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 12, 13, 14, 12, 14, 15,
    15, 14, 16, 15, 16, 17, 17, 16, 18, 17, 18, 19, 19, 18, 20, 8, 9, 10, 8, 10, 11};
inline constexpr int kSwordPoints = int(sizeof(kSword) / sizeof(kSword[0]));

// side 1: the hilt is at the lower left, as in the atlas; side -1: the mirrored sword.
inline void Sword(float side, Point (&points)[kSwordPoints]) {
    constexpr float centre_u = 62.f, centre_v = 56.f, scale = 17.5f / 86.f;
    for (int i = 0; i < kSwordPoints; ++i)
        points[i] = {side * (kSword[i][0] - centre_u) * scale, (centre_v - kSword[i][1]) * scale, kSword[i][0], kSword[i][1]};
}
} // namespace CombatTabIcon
