#pragma once
#include <algorithm>
#include <cstdint>
namespace pet_activities {
struct Ingredient {
    const char* name;
    uint8_t taste, cost;
};
inline constexpr Ingredient food[] = {{"脆黄瓜", 0, 1}, {"海苔饭", 0, 3}, {"甜玉米", 1, 2},
                                      {"苹果块", 1, 1}, {"热鱼汤", 2, 3}, {"蒸南瓜", 2, 2}};
inline constexpr const char* tastes[] = {"脆脆的", "甜甜的", "暖暖的"};
struct Lunch {
    int preference = 0, selection = 0, items[3] = {}, chosen = 0, spent = 0, count = 0;
    void Start(uint32_t seed) {
        *this = Lunch{};
        preference = seed % 3;
        items[0] = preference * 2 + (seed / 3) % 2;
        items[1] = ((preference + 1) % 3) * 2;
        items[2] = ((preference + 2) % 3) * 2 + 1;
    }
    bool Pick() {
        int bit = 1 << selection;
        auto f = food[items[selection]];
        if (count >= 2 || (chosen & bit) || spent + f.cost > 5)
            return false;
        chosen |= bit;
        spent += f.cost;
        ++count;
        return true;
    }
    bool Matched() const {
        for (int i = 0; i < 3; ++i)
            if ((chosen & (1 << i)) && food[items[i]].taste == preference)
                return true;
        return false;
    }
};
struct Tide {
    int lane = 1, steps = 0, shells = 0, wet = 0;
    uint32_t seed = 0;
    int64_t next = 0;
    int SafeLane(int64_t elapsed) const { return (seed + elapsed / 6000) % 3; }
    int Phase(int64_t elapsed) const { return (elapsed % 6000) / 750; }
    bool Advance(int64_t elapsed) {
        if (steps >= 6 || elapsed < next)
            return false;
        next = elapsed + 2800;
        if (Phase(elapsed) >= 6 && lane != SafeLane(elapsed)) {
            steps = std::max(0, steps - 1);
            ++wet;
            return false;
        }
        ++steps;
        if (lane == 1 && Phase(elapsed) < 4)
            ++shells;
        return true;
    }
};
}  // namespace pet_activities
