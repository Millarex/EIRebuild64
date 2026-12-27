#pragma once
#include <initializer_list>
#include <map>
#include <optional>
#include <utility>
#include <vector>

// Sets render states for one scope and puts the map back exactly as it was. A
// state the game never set stays absent: readers fall back to the Direct3D
// default for it, and a zero left in its place would hide that default.
template <class Value>
class ScopedRenderStates
{
public:
    using Map = std::map<int, Value>;

    ScopedRenderStates(Map &states, std::initializer_list<std::pair<int, Value>> values) : states(states)
    {
        previous.reserve(values.size());
        for (const auto &[key, value] : values)
        {
            const auto it = states.find(key);
            previous.emplace_back(key, it == states.end() ? std::nullopt : std::optional<Value>(it->second));
            states[key] = value;
        }
    }
    ~ScopedRenderStates()
    {
        for (auto it = previous.rbegin(); it != previous.rend(); ++it)
        {
            if (it->second)
                states[it->first] = *it->second;
            else
                states.erase(it->first);
        }
    }
    ScopedRenderStates(const ScopedRenderStates &) = delete;
    ScopedRenderStates &operator=(const ScopedRenderStates &) = delete;

private:
    Map &states;
    std::vector<std::pair<int, std::optional<Value>>> previous;
};
