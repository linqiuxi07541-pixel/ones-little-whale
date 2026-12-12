#pragma once
#include <algorithm>
#include <cstdint>
#include "pet_game.h"

namespace pet_progress {
// Append-only save extension. Chapter IDs remain fixed when optional words are added.
struct Progress {
    uint32_t version = 0, level = 0, word_xp = 0, chapter_count = 0;
    uint32_t chapter[pet_game::kWordCapacity] = {};
    uint8_t kinds[pet_game::kWordCapacity] = {}, passed[pet_game::kWordCapacity] = {};
    uint32_t decor_owned = 0, accessory = 0, furniture = 0;
};
inline bool Valid(const Progress& p) {
    if (!p.version)
        return true;
    if (p.version != 1 || p.level > 100 || p.chapter_count > pet_game::kWordCapacity)
        return false;
    if (p.decor_owned > 63 || p.accessory > 3 || p.furniture > 7)
        return false;
    for (int i = 0; i < pet_game::kWordCapacity; ++i)
        if (p.kinds[i] > 3 || p.passed[i] > 1)
            return false;
    return true;
}
inline uint32_t RequiredXp(uint32_t level) { return level * level + 7 * level; }
inline uint32_t Price(uint32_t current) { return 5 + current / 5; }
inline uint32_t RequiredPercent(uint32_t next) {
    return next >= 100  ? 100
           : next >= 99 ? 95
           : next >= 80 ? 75
           : next >= 60 ? 50
           : next >= 40 ? 25
           : next >= 20 ? 10
                        : 0;
}
template <class State>
inline uint32_t Passed(const State& s) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < s.progress.chapter_count; ++i)
        for (uint16_t j = 0; j < s.old.memory_count; ++j)
            if (s.old.memories[j].id == s.progress.chapter[i] && s.progress.passed[j]) {
                ++count;
                break;
            }
    return count;
}
template <class State>
inline uint32_t Xp(const State& s) {
    return s.life.xp + s.progress.word_xp;
}
template <class State>
inline bool Upgrade(State& s) {
    auto& p = s.progress;
    if (p.level >= 100 || !p.chapter_count || Xp(s) < RequiredXp(p.level + 1) ||
        s.old.coins < Price(p.level))
        return false;
    auto needed = (p.chapter_count * RequiredPercent(p.level + 1) + 99) / 100;
    if (Passed(s) < needed)
        return false;
    s.old.coins -= Price(p.level);
    ++p.level;
    pet_game::Changed(s.old);
    return true;
}
}  // namespace pet_progress
