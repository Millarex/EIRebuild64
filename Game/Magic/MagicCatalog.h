#pragma once
#include <string_view>

namespace MagicCatalog {
struct Entry { std::string_view code; int act; float bonus = 0; };
inline constexpr Entry Spells[] = {
    {"arrow",1}, {"lightning",1}, {"acid_ray",1}, {"prot_fire",1}, {"prot_electro",1}, {"prot_acid",1},
    {"infravision",1,7}, {"silence",1,10}, {"stench",1}, {"vision_fog",1}, {"regeneration",1},
    {"slow",1,.5f}, {"shrink",1}, {"light_step",1}, {"endurance",1},
    {"firewall",2}, {"litnwall",2}, {"acid_fog",2}, {"detect_life",2,3.5f}, {"lichdom",2,11},
    {"clairvoyence",2}, {"weak",2,20}, {"enlarge",2,3}, {"fury",2}, {"vitality",2}, {"agility",2},
    {"fireball",3}, {"inv_lit",3}, {"acid_column",3}, {"eagle_sight",3,1}, {"invisibility",3,15},
    {"healing",3}, {"stun",3}, {"antimagic",3}, {"feeblemind",3}
};
inline constexpr Entry Runes[] = {
    {"it",1}, {"ic",1}, {"ff",1}, {"fe",1},
    {"r0",1}, {"a0",1}, {"e0",1}, {"d0",1}, {"m0",1}, {"im0",1}, {"xa1",1}, {"t1",1},
    {"r1",2}, {"a1",2}, {"e1",2}, {"d1",2}, {"m1",2}, {"im1",2}, {"xa2",2}, {"t2",2},
    {"r2",3}, {"a2",3}, {"e2",3}, {"d2",3}, {"m2",3}, {"im2",3}, {"xa3",3}, {"t3",3},
    {"r3",4}, {"a3",4}, {"e3",4}, {"d3",4}, {"m3",4}, {"im3",4}, {"xa4",4}
};
template<class Table>
inline int Act(const Table& table, std::string_view code)
{
    for (const auto& entry : table) if (entry.code == code) return entry.act;
    return 0;
}
inline bool Sold(int act, int shop)
{
    return act > 0 && act <= 3 && shop >= 2 && shop <= 5 && act < shop;
}
inline float Bonus(std::string_view code)
{
    for (const auto& entry : Spells) if (entry.code == code) return entry.bonus;
    if (code == "strength") return 20;
    if (code == "speed") return 1.1f;
    return 0;
}
} // namespace MagicCatalog

// The 0.12 database ends at 63. Keep the existing spell rows and recipes intact.
namespace TrialCharms {
enum Id { LightStep = 64, Endurance, Fury, Vitality, Agility };
struct Recipe { const char* code; const char* source; const char* text; };
inline constexpr Recipe Recipes[] = {
    {"light_step", "speed", u8"Лёгкая поступь\r\nУскоряет только движение."},
    {"endurance", "strength", u8"Выносливость\r\nУвеличивает переносимый вес на величину силы чар."},
    {"fury", "strength", u8"Ярость\r\nЧем меньше здоровья, тем больше урон оружия."},
    {"vitality", "strength", u8"Жизненная сила\r\nКаждая единица силы чар даёт 0,5% к запасу здоровья."},
    {"agility", "speed", u8"Проворство\r\nУскоряет удары и чтение заклинаний."}
};
inline bool Active(int id) { return id >= LightStep && id <= Agility; }
inline float Health(float power) { return 1 + .005f * power; }
inline float Movement(float power) { return 1 + power / 23.f; }
inline float Weapon(float power, float hp, float maximum) {
    if (maximum <= 0 || hp >= maximum) return 1;
    return 1 + .003f * power * (1 - (hp > 0 ? hp : 0) / maximum);
}
} // namespace TrialCharms
