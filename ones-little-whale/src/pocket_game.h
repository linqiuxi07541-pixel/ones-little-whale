#pragma once
#include <cstddef>
#include "pet_game.h"
#include "pet_life.h"
#include "pet_progress.h"
namespace pocket_game {
static_assert(sizeof(pet_game::State) == 60096, "Legacy save layout must not change");
struct State {
    pet_game::State old;
    uint32_t reward_day[pet_game::kWordCapacity] = {}, seen[pet_game::kWordCapacity] = {},
             retry[pet_game::kWordCapacity] = {};
    uint32_t sequence = 0, affection = 0, feeds = 0, plays = 0;
    pet_life::Life life;
    pet_progress::Progress progress;
};
constexpr size_t kV4StateBytes = offsetof(State, progress);
static_assert(kV4StateBytes == 96256, "v4 save prefix must remain identical");
constexpr size_t kV3StateBytes = offsetof(State, life);
static_assert(kV3StateBytes == 96112, "v3 save prefix must remain identical");
inline void Migrate(State& s) {
    auto& b = s.old;
    if (b.reserved == 3)
        return;
    pet_game::AddCoins(b, b.principal);
    b.principal = b.maturity = 0;
    b.outfit_owned = (b.outfit_owned & 7) | 1;
    b.outfit = std::min<uint8_t>(b.outfit, 2);
    b.pending_kind = 0;
    b.first_try = 1;
    b.reserved = 3;
    pet_game::Changed(b);
}
inline bool Valid(const State& s) {
    return pet_game::Valid(s.old) && s.old.reserved == 3 && s.old.principal == 0 &&
           s.affection <= 99 && pet_life::Valid(s.life) && pet_progress::Valid(s.progress);
}
inline uint32_t Day(uint32_t now) {
    return now >= pet_game::kValidTime ? (now + 8 * 3600) / 86400 : 0;
}
// Transient lesson state. Do not append per-session counters to the flash image.
enum class StudyKind { New, Review, Retry, Practice };
struct StudyInfo {
    StudyKind kind = StudyKind::New;
    int step = 0, remaining_new = 0, remaining_due = 0, remaining_retry = 0, passed_count = 0;
    bool passed = false, just_passed = false;
    int next_days = 0;
};
constexpr uint16_t kIntervals[] = {0, 1, 3, 7, 14, 30, 60};
constexpr int kPracticeLength = 10;
// Earlier releases left some successfully corrected words on step zero.
// Do not infer a missing direction, grant rewards, or clear an outstanding retry.
inline void RepairStudy(State& s) {
    bool changed = false;
    for (int i = 0; i < s.old.memory_count; ++i) {
        auto& m = s.old.memories[i];
        if (!m.direction && !m.stage && m.successes && !s.retry[i]) {
            m.stage = 1;
            m.interval = 1;
            changed = true;
        }
    }
    if (changed)
        pet_game::Changed(s.old);
}
inline bool Due(const pet_game::WordMemory& m, uint32_t now) {
    return now >= pet_game::kValidTime && m.due && now >= m.due;
}
inline bool Fresh(const pet_game::WordMemory& m) { return !m.successes && !m.failures && !m.stage; }
// Untimed first answers and retries get a real deadline once the clock is available.
// Never rebase already dated words, even when an offline session preceded this one.
inline void AnchorStudy(State& s, uint32_t now) {
    if (now < pet_game::kValidTime)
        return;
    bool changed = false;
    for (int i = 0; i < s.old.memory_count; ++i) {
        auto& m = s.old.memories[i];
        if (m.direction || Fresh(m))
            continue;
        if (s.reward_day[i] == UINT32_MAX) {
            s.reward_day[i] = Day(now);
            changed = true;
        }
        if (!m.due) {
            m.last = now;
            m.due = now + (s.retry[i] ? 600u : 86400u);
            changed = true;
        }
    }
    if (changed)
        pet_game::Changed(s.old);
}
inline void StudyProgress(State& s, StudyInfo& info, uint32_t id, uint32_t now) {
    auto* m = pet_game::Memory(s.old, id, 0, false);
    if (!m)
        return;
    int i = m - s.old.memories;
    info.passed = s.progress.passed[i];
    info.step = info.passed ? 4 : std::min<int>(3, m->stage);
    if (now >= pet_game::kValidTime && m->due > now && !s.retry[i])
        info.next_days = 1 + (m->due - now - 1) / 86400u;
}
inline bool Answer(State& s, uint32_t id, bool correct, uint32_t now) {
    auto& b = s.old;
    if (!b.pending || b.pending_word != id)
        return false;
    auto* m = pet_game::Memory(b, id, 0, true);
    bool reward = false;
    if (m) {
        int i = int(m - b.memories);
        ++s.sequence;
        s.seen[i] = s.sequence;
        auto day = Day(now);
        if (!day)
            now = 0;
        const bool retry = s.retry[i] != 0;
        if (correct) {
            const bool fresh = Fresh(*m);
            const bool due = !retry && Due(*m, now);
            const bool spaced = due && (!m->last || (now > m->last && now - m->last >= 20 * 3600));
            if (fresh || (spaced && s.reward_day[i] != day)) {
                pet_game::AddCoins(b, fresh ? 4 : 2);
                s.progress.word_xp += fresh ? 4 : 3;
                s.reward_day[i] = day ? day : UINT32_MAX;
                reward = true;
                ++b.correct;
            } else if (day && s.reward_day[i] == UINT32_MAX)
                s.reward_day[i] = day;
            m->successes = std::min(65535, m->successes + 1);
            // Extra drills cannot advance a step, postpone a due date, or reset the
            // last spaced recall. A repaired mistake starts at one or keeps its
            // reduced stage, with a check tomorrow and no second payout.
            if (fresh || due || retry) {
                if (fresh || spaced)
                    m->stage = std::min(6, m->stage + 1);
                else if (retry && !m->stage)
                    m->stage = 1;
                m->interval = retry ? 1 : std::max<uint16_t>(1, kIntervals[m->stage]);
                m->due = now ? now + m->interval * 86400u : 0;
                m->last = now;
            }
            if (fresh || spaced || (retry && m->stage == 1))
                s.progress.kinds[i] |= 1u << b.pending_kind;
            if (spaced && m->stage >= 4 && s.progress.kinds[i] == 3 && !s.progress.passed[i]) {
                s.progress.passed[i] = 1;
                s.progress.word_xp += 10;
                pet_game::AddCoins(b, 6);
            }
            s.retry[i] = 0;
            if (spaced)
                ++b.reviewed;
        } else {
            m->failures = std::min(65535, m->failures + 1);
            if (!retry && m->stage)
                --m->stage;
            m->last = now;
            m->interval = 0;
            m->due = now ? now + 600 : 0;
            s.retry[i] = s.sequence + 3;
        }
    }
    b.last_word = id;
    b.pending = 0;
    b.pending_word = 0;
    if (b.hunger)
        b.hunger--;
    pet_game::Changed(b);
    return reward;
}
inline bool Feed(State& s) {
    auto& b = s.old;
    if (b.hunger >= 100)
        return false;
    if (b.coins)
        --b.coins;
    b.hunger = std::min(100, b.hunger + 15);
    s.affection = std::min<uint32_t>(99u, s.affection + 2);
    ++s.feeds;
    pet_game::Changed(b);
    return true;
}
inline bool Buy(State& s, int outfit) {
    if (outfit < 0 || outfit > 2)
        return false;
    constexpr uint32_t prices[] = {0, 350, 600};
    auto& b = s.old;
    if (!(b.outfit_owned & (1u << outfit))) {
        if (b.coins < prices[outfit])
            return false;
        b.coins -= prices[outfit];
        b.outfit_owned |= 1u << outfit;
    }
    b.outfit = outfit;
    pet_game::Changed(b);
    return true;
}
}  // namespace pocket_game
