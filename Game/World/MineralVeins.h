#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Рудные жилы. На картах это просто камни; какие из них можно разработать, сказано в Assets/maps/*/veins.json.
// Сборщик кладёт список в таблицу Lua MineralVeins, пакет мода читает её при запуске. Сами карты не меняются:
// камень становится рычагом с одним положением, когда загружается карта. Как устроено: docs/engine/mineral-veins.md.
namespace MineralVeins {
// На картах мода так выглядят все жилы и ничто другое, рычагов с этой моделью нет.
constexpr const char* Model = "nmomt302";
// Вид выработанной жилы: обычная порода, развёртка у текстур жил общая.
constexpr const char* SpentTexture = "rockore";

struct Vein {
    std::string map;
    int object = 0;
    std::string material;
    int amount = 0;
};

inline std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

inline bool IsModel(const char* name) { return name && Lower(name) == Model; }

// "Maps\\Zone1.mob" и "zone1" это одна карта.
inline std::string MapName(const char* file)
{
    std::string name = file ? file : "";
    const auto slash = name.find_last_of("\\/");
    if (slash != std::string::npos) name.erase(0, slash + 1);
    const auto dot = name.find_last_of('.');
    if (dot != std::string::npos) name.erase(dot);
    return Lower(name);
}

// Имя вещи, как его понимает CreateItem и скрипты карт. percent: ползунок F10.
inline std::string ItemName(const Vein& vein, float percent = 100)
{
    const int amount = (std::max)(1, int(std::lround(vein.amount * percent * .01f)));
    return "material." + vein.material + "[" + std::to_string(amount) + "]";
}

class List {
public:
    void Add(Vein vein)
    {
        vein.map = MapName(vein.map.c_str());
        if (vein.map.empty() || vein.object <= 0 || vein.material.empty() || vein.amount <= 0)
            throw std::runtime_error("MineralVeins: invalid row, map=" + vein.map + " object=" + std::to_string(vein.object));
        if (Find(vein.map.c_str(), vein.object))
            throw std::runtime_error("MineralVeins: repeated object " + std::to_string(vein.object) + " on " + vein.map);
        veins.push_back(std::move(vein));
    }
    const Vein* Find(const char* map, int object) const
    {
        const auto name = MapName(map);
        const auto found = std::find_if(veins.begin(), veins.end(), [&](const Vein& vein) { return vein.object == object && vein.map == name; });
        return found == veins.end() ? nullptr : &*found;
    }
    const std::vector<Vein>& All() const { return veins; }
    void Clear() { veins.clear(); }

private:
    std::vector<Vein> veins;
};
}
