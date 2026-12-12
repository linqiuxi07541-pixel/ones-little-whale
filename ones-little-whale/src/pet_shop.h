#pragma once
#include "pocket_game.h"
namespace pet_shop {
inline constexpr int count = 12;
inline constexpr const char* names[] = {"经典女仆", "海边水手", "星月睡衣", "贝壳发夹",
                                        "星星发夹", "樱花发夹", "暖光台灯", "软软抱枕",
                                        "窗边小花", "小鱼饼干", "草莓布丁", "暖暖可可"};
inline constexpr uint32_t prices[] = {0, 350, 600, 80, 120, 180, 120, 260, 450, 8, 10, 12};
inline bool Owned(const pocket_game::State& s, int item) {
    return item < 3   ? (s.old.outfit_owned & (1u << item)) != 0
           : item < 9 ? (s.progress.decor_owned & (1u << (item - 3))) != 0
                      : false;
}
inline bool Buy(pocket_game::State& s, int item) {
    if (item < 0 || item >= count)
        return false;
    if (item < 3)
        return pocket_game::Buy(s, item);
    if (item >= 9 && (!pet_life::Available(s.life) || s.life.sleeping))
        return false;
    if (!Owned(s, item)) {
        if (s.old.coins < prices[item])
            return false;
        s.old.coins -= prices[item];
    }
    if (item < 9)
        s.progress.decor_owned |= 1u << (item - 3);
    if (item < 6)
        s.progress.accessory = s.progress.accessory == uint32_t(item - 2) ? 0 : item - 2;
    else if (item < 9)
        s.progress.furniture ^= 1u << (item - 6);
    else {
        s.old.hunger = std::min(100, int(s.old.hunger) + 10);
        s.life.joy = std::min<uint32_t>(100, s.life.joy + 8);
    }
    pet_game::Changed(s.old);
    return true;
}
}  // namespace pet_shop
