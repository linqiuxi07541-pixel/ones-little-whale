#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

// Pure game rules, shared by the device and host-side regression tests.
// This release uses a transparent interval scheduler; it is NOT FSRS.
namespace pet_game {
constexpr int kWordCapacity = 3000;
constexpr uint32_t kValidTime = 1704067200;
struct WordMemory {
    uint32_t id = 0, due = 0, last = 0;
    uint16_t interval = 0, successes = 0, failures = 0;
    uint8_t stage = 0, direction = 0;
};
struct State {
    uint32_t version = 1, seed = 0x63d715ab, revision = 1;
    uint32_t turns = 0, coins = 120, principal = 0, maturity = 0;
    uint32_t correct = 0, reviewed = 0, bank_claims = 0, achievements = 0;
    uint32_t outfit_owned = 1, visits = 0, last_word = 0, pending_word = 0;
    uint32_t question_seed = 0, active_seconds = 0;
    uint16_t hunger = 80, mood = 80, energy = 80;
    uint8_t position = 0, dice = 0, outfit = 0, event = 255;
    uint8_t shops[12] = {};
    uint8_t pending_kind = 0, pending = 0, first_try = 1, reserved = 0;
    uint16_t memory_count = 0;
    WordMemory memories[kWordCapacity] = {};
};
inline uint32_t Hash(const char* s) {
    uint32_t h = 2166136261u;
    while (*s) {
        h ^= static_cast<uint8_t>(*s++);
        h *= 16777619u;
    }
    return h ? h : 1;
}
inline uint32_t Random(State& s) {
    s.seed ^= s.seed << 13;
    s.seed ^= s.seed >> 17;
    s.seed ^= s.seed << 5;
    if (!s.seed)
        s.seed = 0x63d715ab;
    return s.seed;
}
inline void Changed(State& s) { ++s.revision; }
inline void AddCoins(State& s, uint32_t n) { s.coins = std::min<uint32_t>(999999u, s.coins + n); }
inline WordMemory* Memory(State& s, uint32_t id, uint8_t direction, bool create) {
    for (int i = 0; i < s.memory_count; ++i)
        if (s.memories[i].id == id && s.memories[i].direction == direction)
            return &s.memories[i];
    if (!create || s.memory_count >= kWordCapacity)
        return nullptr;
    auto& m = s.memories[s.memory_count++];
    m = {};
    m.id = id;
    m.direction = direction;
    return &m;
}
inline void Achievements(State& s) {
    if (s.correct >= 1)
        s.achievements |= 1u;
    if (s.correct >= 10) {
        s.achievements |= 2u;
        s.outfit_owned |= 2u;
    }
    if (s.reviewed >= 3) {
        s.achievements |= 4u;
        s.outfit_owned |= 4u;
    }
    if (s.bank_claims)
        s.achievements |= 8u;
    int owned = 0;
    for (auto n : s.shops)
        owned += n != 0;
    if (owned >= 1)
        s.achievements |= 16u;
    if (s.visits >= 12) {
        s.achievements |= 32u;
        s.outfit_owned |= 8u;
    }
}
inline bool Deposit(State& s) {
    if (s.principal || s.coins < 50)
        return false;
    s.coins -= 50;
    s.principal = 50;
    s.maturity = s.turns + 6;
    Changed(s);
    return true;
}
inline uint32_t Withdraw(State& s) {
    if (!s.principal)
        return 0;
    uint32_t amount = s.principal;
    if (s.turns >= s.maturity) {
        amount += 5;
        ++s.bank_claims;
    }
    AddCoins(s, amount);
    s.principal = s.maturity = 0;
    Achievements(s);
    Changed(s);
    return amount;
}
inline bool BuyShop(State& s) {
    auto& level = s.shops[s.position];
    if (s.position % 3 != 0 || level >= 3)
        return false;
    const uint32_t price = 40 + level * 30;
    if (s.coins < price)
        return false;
    s.coins -= price;
    ++level;
    Achievements(s);
    Changed(s);
    return true;
}
inline uint32_t Advance(State& s) {
    if (s.pending)
        return 0;
    s.dice = 1 + Random(s) % 3;
    s.position = (s.position + s.dice) % 12;
    ++s.turns;
    ++s.visits;
    s.hunger = s.hunger > 2 ? s.hunger - 2 : 0;
    s.energy = s.energy > 1 ? s.energy - 1 : 0;
    uint32_t income = 0;
    for (auto level : s.shops)
        income += level * 2;
    AddCoins(s, income);
    Achievements(s);
    Changed(s);
    return income;
}
inline int Event(State& s) {
    int e = Random(s) % 6;
    if (e == s.event)
        e = (e + 1) % 6;
    s.event = e;
    switch (e) {
        case 0:
            AddCoins(s, 12);
            break;
        case 1:
            s.energy = std::min(100, s.energy + 12);
            break;
        case 2:
            AddCoins(s, 6);
            s.mood = std::min(100, s.mood + 8);
            break;
        case 3:
            s.coins -= std::min<uint32_t>(s.coins, 5u);
            break;
        case 4:
            s.hunger = std::min(100, s.hunger + 15);
            break;
        case 5:
            AddCoins(s, 18);
            break;
    }
    Changed(s);
    return e;
}
// Correctness is evaluated by the UI. Hints/second attempts never earn coins.
inline bool Answer(State& s, uint32_t id, uint8_t kind, bool correct, uint32_t now) {
    if (!s.pending || s.pending_word != id || s.pending_kind != kind)
        return false;
    auto* m = Memory(s, id, kind, true);
    if (!m) {
        s.pending = 0;
        s.pending_word = 0;
        Changed(s);
        return false;
    }
    bool reward = false;
    if (!s.first_try) {
        // A just-shown answer is exposure, not evidence of remembering.
        m->due = now >= kValidTime ? now + 600 : 0;
    } else if (correct) {
        const bool spaced = now >= kValidTime && m->last >= kValidTime && now > m->last &&
                            now - m->last >= 20 * 3600;
        const bool eligible =
            m->successes == 0 || (now >= kValidTime && m->due >= kValidTime && now >= m->due);
        if (eligible) {
            ++s.correct;
            AddCoins(s, 8);
            reward = true;
            if (spaced)
                ++s.reviewed;
        }
        m->successes = std::min(65535, m->successes + 1);
        // Do not advance memory stage just by farming the same session.
        if (m->stage == 0 || spaced)
            m->stage = std::min(6, m->stage + 1);
        constexpr uint16_t days[] = {0, 1, 2, 4, 8, 16, 30};
        m->interval = days[m->stage];
        if (eligible || m->due == 0)
            m->due = now >= kValidTime ? now + uint32_t(m->interval) * 86400 : 0;
    } else {
        m->failures = std::min(65535, m->failures + 1);
        m->stage = m->stage > 1 ? m->stage - 1 : 0;
        m->due = now >= kValidTime ? now + 600 : 0;
    }
    if (now >= kValidTime)
        m->last = now;
    s.last_word = id;
    s.pending = 0;
    s.pending_word = 0;
    s.mood = std::min(100, s.mood + 3);
    Achievements(s);
    Changed(s);
    return reward;
}
inline uint32_t Checksum(const void* p, size_t n) {
    uint32_t h = 2166136261u;
    auto* b = static_cast<const uint8_t*>(p);
    while (n--) {
        h ^= *b++;
        h *= 16777619u;
    }
    return h;
}
inline bool Valid(const State& s) {
    if (s.version != 1 || s.memory_count > kWordCapacity || s.position >= 12 || s.hunger > 100 ||
        s.mood > 100 || s.energy > 100 || s.outfit > 3 || s.coins > 999999 || s.principal > 50 ||
        s.pending_kind > 1 || s.pending > 1)
        return false;
    for (auto n : s.shops)
        if (n > 3)
            return false;
    for (int i = 0; i < s.memory_count; ++i)
        if (s.memories[i].direction > 1 || s.memories[i].stage > 6)
            return false;
    return true;
}
}  // namespace pet_game
