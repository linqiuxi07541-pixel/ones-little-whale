#pragma once
#include <algorithm>
#include <cstdint>

namespace pet_life {
// Fixed-width append-only state. Old compressed saves keep their exact prefix.
struct Life {
    uint32_t version = 0, last_utc = 0, unsynced_seconds = 0, seconds = 0;
    uint32_t age_minutes = 0, xp = 0, cared_days = 0, care_day = UINT32_MAX;
    uint32_t daily_xp = 0, xp_day = UINT32_MAX, care_mask = 0;
    uint32_t last_gain[4] = {}, habits[4] = {};
    uint32_t neglect_minutes = 0, trip_end = 0, trip_id = 0, gift = 0;
    uint32_t trips = 0, cleanings = 0, wins = 0, meals = 0;
    uint32_t collection = 0, achievements = 0, generations = 1;
    uint32_t joy = 75, energy = 75, clean = 75, trust = 85;
    uint8_t stage = 0, sleeping = 0, boarding = 0, ended = 0;
    uint8_t illness = 0, accessory = 0, reserved[2] = {};
};
inline bool Valid(const Life& l) {
    return l.version == 0 ||
           (l.version == 1 && l.joy <= 100 && l.energy <= 100 && l.clean <= 100 && l.trust <= 100 &&
            l.stage <= 3 && l.sleeping <= 1 && l.boarding <= 1 && l.ended <= 1 && l.illness <= 1 &&
            l.gift <= 12 && l.trip_id < 4 && l.accessory <= 3 && l.seconds < 60);
}
inline void Init(Life& l) {
    if (l.version == 0) {
        l = Life{};
        l.version = 1;
    }
}
inline uint32_t Day(const Life& l, uint32_t utc) {
    return utc ? (utc + 8 * 3600) / 86400 : l.age_minutes / 1440;
}
inline const char* StageName(const Life& l) {
    const char* names[] = {"初来乍到", "小小帮手", "见习管家", "默契伙伴"};
    return names[std::min<int>(3, l.stage)];
}
inline int Relation(const Life& l) {
    if (l.ended)
        return 4;
    if (l.neglect_minutes >= 48 * 60 || l.trust < 20)
        return 3;
    if (l.neglect_minutes >= 24 * 60 || l.trust < 40)
        return 2;
    if (l.neglect_minutes >= 4 * 60 || l.trust < 65)
        return 1;
    return 0;
}
inline const char* RelationName(const Life& l) {
    const char* names[] = {"愿意亲近", "有点生气", "渐渐疏远", "准备离开", "本轮结束"};
    return names[Relation(l)];
}
inline const char* Need(const Life& l, int hunger) {
    if (l.ended)
        return "她已离开小屋";
    if (l.boarding)
        return "安心托管中";
    if (l.trip_end)
        return "正在外面探索";
    if (l.gift)
        return "带了礼物回来";
    if (Relation(l) == 3)
        return "请看看关系提醒";
    if (l.sleeping)
        return "嘘，正在睡觉";
    if (hunger < 25)
        return "肚子咕咕叫";
    if (l.illness)
        return "今天不太舒服";
    if (l.energy < 25)
        return "想休息一下";
    if (l.clean < 30)
        return "想洗个泡泡澡";
    if (l.joy < 35)
        return "想和你玩一会";
    if (Relation(l))
        return "需要一点陪伴";
    return "今天也很开心";
}
inline void Grow(Life& l) {
    if (l.stage < 1 && l.xp >= 20 && l.cared_days >= 2 && l.age_minutes >= 1440)
        l.stage = 1;
    if (l.stage < 2 && l.xp >= 70 && l.cared_days >= 4 && l.age_minutes >= 3 * 1440)
        l.stage = 2;
    if (l.stage < 3 && l.xp >= 180 && l.cared_days >= 8 && l.age_minutes >= 7 * 1440)
        l.stage = 3;
}
// A useful action counts once per category per hour, with a daily growth cap.
inline void RewardCare(Life& l, int category, uint32_t utc, int points = 3) {
    if (l.ended || l.boarding || category < 0 || category > 3)
        return;
    uint32_t day = Day(l, utc);
    if (l.care_day != day) {
        l.care_day = day;
        ++l.cared_days;
        l.care_mask = 0;
    }
    l.care_mask |= 1u << category;
    if (l.xp_day != day) {
        l.xp_day = day;
        l.daily_xp = 0;
    }
    if (l.last_gain[category] && l.age_minutes + 1 - l.last_gain[category] < 60)
        return;
    l.last_gain[category] = l.age_minutes + 1;
    ++l.habits[category];
    uint32_t gain = std::min<uint32_t>(points, 5 - std::min<uint32_t>(5, l.daily_xp));
    l.daily_xp += gain;
    l.xp += gain;
    l.trust = std::min<uint32_t>(100, l.trust + 3);
    Grow(l);
}
// delta is monotonic elapsed time. UTC catches up time spent powered off, without
// double-counting an online session that starts before the clock is synchronized.
template <class Hunger>
inline bool Advance(Life& l, Hunger& hunger, uint32_t delta, uint32_t utc) {
    Init(l);
    uint32_t elapsed = delta;
    if (utc) {
        if (!l.last_utc) {
            if (l.care_day != UINT32_MAX)
                l.care_day = Day(l, utc);
            if (l.xp_day != UINT32_MAX)
                l.xp_day = Day(l, utc);
        }
        if (l.last_utc && utc >= l.last_utc) {
            uint32_t gap = utc - l.last_utc;
            elapsed = gap > l.unsynced_seconds ? gap - l.unsynced_seconds : 0;
        }
        l.last_utc = utc;
        l.unsynced_seconds = 0;
    } else
        l.unsynced_seconds = std::min<uint32_t>(604800, l.unsynced_seconds + delta);
    elapsed = std::min<uint32_t>(604800, elapsed);
    if (l.boarding || l.ended)
        return false;
    l.seconds += elapsed;
    uint32_t minutes = l.seconds / 60;
    l.seconds %= 60;
    if (!minutes)
        return false;
    for (uint32_t i = 0; i < minutes && !l.ended; ++i) {
        ++l.age_minutes;
        uint32_t when = utc ? utc - (minutes - 1 - i) * 60 : 0;
        int hour = when ? ((when + 8 * 3600) / 3600) % 24 : 12;
        bool night = hour >= 21 || hour < 7;
        bool rest = l.sleeping || (night && !l.trip_end);
        if (l.age_minutes % (rest ? 40 : 20) == 0 && hunger)
            --hunger;
        if (l.age_minutes % 20 == 0 && l.clean)
            --l.clean;
        if (l.age_minutes % 30 == 0 && l.joy)
            --l.joy;
        if (l.age_minutes % 10 == 0) {
            if (rest)
                l.energy = std::min<uint32_t>(100, l.energy + 4);
            else if (l.energy)
                --l.energy;
        }
        bool critical = hunger < 15 || l.clean < 15 || l.joy < 10 || (!rest && l.energy < 10);
        if (critical) {
            ++l.neglect_minutes;
            if (l.neglect_minutes % 60 == 0)
                l.trust = l.trust > 2 ? l.trust - 2 : 0;
            if (l.neglect_minutes >= 8 * 60)
                l.illness = 1;
            if (l.neglect_minutes >= 72 * 60 && l.trust <= 10)
                l.ended = 1;
        } else
            l.neglect_minutes = 0;
        if (l.trip_end && l.age_minutes >= l.trip_end) {
            // Outcome assigned at departure, so reboot cannot reroll a gift.
            l.trip_end = 0;
        }
    }
    Grow(l);
    return true;
}
inline bool Available(const Life& l) { return !l.ended && !l.boarding && !l.trip_end; }
template <class State>
inline int Care(State& s, int choice, uint32_t utc) {
    auto& l = s.life;
    if (!Available(l))
        return -1;
    if (choice == 0) {
        if (s.old.hunger >= 95)
            return 0;
        s.old.hunger = std::min<int>(100, s.old.hunger + 25);
        l.joy = std::min<uint32_t>(100, l.joy + 3);
        l.sleeping = 0;
        ++l.meals;
        ++s.feeds;
        RewardCare(l, 0, utc);
    } else if (choice == 1) {
        if (l.clean >= 95)
            return 0;
        l.clean = std::min<uint32_t>(100, l.clean + 40);
        l.joy = std::min<uint32_t>(100, l.joy + 5);
        ++l.cleanings;
        RewardCare(l, 1, utc);
    } else if (choice == 2) {
        l.sleeping = !l.sleeping;
        if (l.sleeping && l.energy < 70)
            RewardCare(l, 1, utc);
    } else {
        if (!l.illness)
            return 0;
        if (s.old.hunger < 25 || l.clean < 30)
            return -2;
        l.illness = 0;
        l.energy = std::max<uint32_t>(30, l.energy);
        l.joy = std::min<uint32_t>(100, l.joy + 10);
        RewardCare(l, 1, utc);
    }
    s.affection = std::min<uint32_t>(99, s.affection + 1);
    return 1;
}
inline bool Play(Life& l, uint32_t utc, bool won, bool pat = false) {
    if (!Available(l) || l.sleeping || (!pat && l.energy < 10))
        return false;
    uint32_t before = l.joy;
    l.joy = std::min<uint32_t>(100, l.joy + (pat ? 3 : won ? 15 : 7));
    if (!pat) {
        l.energy = l.energy > 4 ? l.energy - 4 : 0;
        if (won)
            ++l.wins;
    }
    if (before < 90)
        RewardCare(l, 2, utc, pat ? 1 : 3);
    return true;
}
inline bool Depart(Life& l, int destination, uint32_t random) {
    if (!Available(l) || l.sleeping || l.gift || destination < 0 || destination > 3 ||
        destination > l.stage || l.energy < uint32_t(25 + destination * 10))
        return false;
    l.trip_id = destination;
    l.energy -= 10 + destination * 5;
    l.trip_end = l.age_minutes + 3 + destination * 4;
    // gift is hidden until the trip finishes.
    l.gift = 1 + destination * 3 + random % 3;
    return true;
}
inline bool Collect(Life& l, uint32_t utc) {
    if (!l.gift || l.trip_end || l.ended || l.boarding)
        return false;
    l.collection |= 1u << (l.gift - 1);
    l.gift = 0;
    ++l.trips;
    l.joy = std::min<uint32_t>(100, l.joy + 10);
    RewardCare(l, 3, utc, 4);
    return true;
}
inline uint32_t CountBits(uint32_t n) {
    uint32_t r = 0;
    while (n) {
        r += n & 1;
        n >>= 1;
    }
    return r;
}
template <class State>
inline uint32_t UnlockedAchievements(const State& s) {
    const auto& l = s.life;
    uint32_t r = 0;
    if (l.meals >= 3)
        r |= 1;
    if (l.cleanings >= 3)
        r |= 2;
    if (l.wins >= 3)
        r |= 4;
    if (l.cared_days >= 3)
        r |= 8;
    if (l.trips >= 3)
        r |= 16;
    if (CountBits(l.collection) >= 6)
        r |= 32;
    if (s.old.memory_count >= 20)
        r |= 64;
    if (l.stage >= 3)
        r |= 128;
    return r;
}
inline void Restart(Life& l, uint32_t utc) {
    uint32_t generation = l.generations + 1;
    const uint32_t word_medals = l.achievements & 0xffffff00u;
    l = Life{};
    Init(l);
    l.achievements = word_medals;
    l.last_utc = utc;
    l.generations = generation;
}
}  // namespace pet_life
