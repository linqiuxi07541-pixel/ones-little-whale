#include "desktop_pet.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>
#include <mutex>
#include <new>
#include <string>
#include <type_traits>
#include <vector>
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_spiffs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "house_ui.h"
#include "pet_activities.h"
#include "pet_shop.h"
#include "pet_words.h"
#include "pocket_extra53.h"
#include "pocket_game.h"
#include "pocket_ui.h"
#include "pocket_words.h"
#include "vocab_bank.h"
namespace desktop_pet {
namespace {
using namespace pocket_ui;
using pocket_game::State;
using vocab_bank::Word;
enum View {
    Home,
    Cover,
    Interact,
    Action,
    Play,
    Quiz,
    Correct,
    Explain,
    Result,
    Mistakes,
    Wardrobe,
    Buy,
    OutfitInfo,
    SettingsView,
    Message,
    CareMenu,
    PlayMenu,
    GrowthMenu,
    Vitals,
    GrowthInfo,
    Achievements,
    Collection,
    TripMenu,
    TripReport,
    MemoryGame,
    ReactGame,
    GuessGame,
    BoardingConfirm,
    EndView,
    RestartConfirm,
    LunchGame,
    TideGame,
    WordBook,
    WordBadges
};
struct Header {
    uint32_t magic, bytes, revision, checksum;
};
struct Explanation {
    std::string title, word, meaning;
    std::vector<std::string> lines;
};
struct Context {
    std::recursive_mutex mutex;
    State* state = nullptr;
    std::vector<Word> words;
    std::vector<uint16_t> word_ids;
    uint16_t indexed_records = 0;
    uint32_t stats_revision = 0;
    int study_group = 0, study_total = 0;
    vocab_bank::Stats group_stats{};
    pocket_game::StudyInfo study;
    bool practice = false, study_clock_valid = false;
    std::vector<bool> retry_asked;
    View view = Home, parent = Interact;
    int feature = 0, wardrobe = 0, word = -1, answer = 0, picked = 0, options[4] = {}, ex_page = 0,
        round = 0, correct = 0, earned = 0, play_target = 0, play_round = 0, play_score = 0;
    int action = 0, request = 0, selected = 0;
    int sound_head = 0, sound_count = 0, sound_dropped = 0;
    uint8_t sounds[8] = {};
    int64_t sound_time[8] = {};
    View remote_parent = Cover;
    int book_group = 0, badge = 0;
    bool paused = false;
    int64_t paused_at = 0, proud_until = 0, full_until = 0;
    View action_return = Interact;
    int game_seq[4] = {}, game_length = 2, game_pos = 0, game_number = 1;
    bool game_show = true;
    pet_activities::Lunch lunch;
    pet_activities::Tide tide;
    View wardrobe_parent = Cover;
    int64_t life_tick_ms = 0;
    int64_t started = 0, play_wait = 0;
    uint32_t ui_revision = 1;
    std::vector<int> wrong;
    std::vector<Explanation> explanations;
    std::string message;
    std::atomic<uint32_t> saved{0}, errors{0};
    std::atomic<bool> save_fault{false};
    std::atomic<int> last_save_errno{0};
    std::atomic<int> last_save_stage{0}, last_gc_result{0};
    std::atomic<uint8_t> queued_key{0};
    bool storage = false;
} ctx;
const char* features[] = {"记单词", "电台", "相册", "衣柜", "成长"};
const char* gifts[] = {"玻璃弹珠", "四叶草",   "小纸风车", "彩色贝壳", "海星发卡",   "漂流瓶",
                       "枫叶书签", "蘑菇徽章", "松果朋友", "月亮石",   "星空明信片", "银河丝带"};
const char* destinations[] = {"庭院散步", "海边寻宝", "森林漫游", "星空营地"};
const char* achievement_names[] = {"三餐小管家", "干净小屋",   "游戏搭档",   "三天的陪伴",
                                   "探索爱好者", "六件纪念品", "认识二十词", "默契伙伴"};
const char* outfits[] = {"经典女仆", "海边水手", "星月睡衣"};
const char* descriptions[] = {"奶油白围裙，经典小礼服。", "水手帽，金色领结，百褶裙。",
                              "月亮睡帽，星星长裤，软拖鞋。"};
constexpr int prices[] = {0, 350, 600};
uint32_t Now() {
    auto t = time(nullptr);
    return t >= pet_game::kValidTime ? uint32_t(t) : 0;
}
int64_t Ms() { return esp_timer_get_time() / 1000; }
void Enter(View v) {
    if (v != ctx.view)
        ctx.selected = 0;
    ctx.view = v;
    ++ctx.ui_revision;
}
void SetBoarding(bool boarding) {
    auto& life = ctx.state->life;
    if (!boarding) {
        // A pickup can precede the first tick or clock sync after reboot.
        // Forget the pre-boarding timestamp even offline, so a later sync
        // cannot charge the protected interval as time without care.
        life.last_utc = Now();
        life.unsynced_seconds = 0;
        ctx.life_tick_ms = Ms();
    }
    life.boarding = boarding;
    pet_game::Changed(ctx.state->old);
    Enter(Home);
}
void QueueSound(int kind) {
    if (ctx.sound_count == 8) {
        ctx.sound_head = (ctx.sound_head + 1) % 8;
        --ctx.sound_count;
        ++ctx.sound_dropped;
    }
    int i = (ctx.sound_head + ctx.sound_count) % 8;
    ctx.sounds[i] = kind;
    ctx.sound_time[i] = Ms();
    ++ctx.sound_count;
}
void Say(const std::string& s, View parent) {
    ctx.message = s;
    ctx.parent = parent;
    ctx.ex_page = 0;
    Enter(Message);
}
// Zero-run encoding keeps unused vocabulary slots off flash. Decode/compare in
// small blocks, with an exact expanded length and the original full-state checksum.
size_t EncodedSize(const State& s) {
    auto* bytes = reinterpret_cast<const uint8_t*>(&s);
    size_t result = sizeof(Header);
    for (size_t offset = 0; offset < sizeof(s);) {
        bool zero = bytes[offset] == 0;
        size_t n = 1;
        while (n < 128 && offset + n < sizeof(s) && (bytes[offset + n] == 0) == zero)
            ++n;
        result += 1 + (zero ? 0 : n);
        offset += n;
    }
    return result;
}
bool ReadPayload(FILE* f, uint8_t* destination, const uint8_t* expected, size_t size,
                 bool encoded) {
    uint8_t block[128];
    for (size_t offset = 0; offset < size;) {
        int token = encoded ? fgetc(f) : 0;
        if (token == EOF)
            return false;
        size_t n = encoded ? (token & 127) + 1 : std::min(sizeof(block), size - offset);
        if (n > size - offset)
            return false;
        if (encoded && (token & 128))
            memset(block, 0, n);
        else if (fread(block, 1, n, f) != n)
            return false;
        if (expected && memcmp(block, expected + offset, n) != 0)
            return false;
        if (destination)
            memcpy(destination + offset, block, n);
        offset += n;
    }
    return fgetc(f) == EOF && !ferror(f);
}
template <class T>
bool ReadSlot(const char* path, T& s, uint32_t magic) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    Header h{};
    bool ok = fread(&h, sizeof(h), 1, f) == 1 &&
              (h.bytes == sizeof(s) ||
               (std::is_same_v<T, State> && (h.bytes == pocket_game::kV3StateBytes ||
                                             h.bytes == pocket_game::kV4StateBytes))) &&
              (h.magic == magic || (magic == 0x33544550 && h.magic == 0x34544550));
    if constexpr (std::is_same_v<T, State>) {
        if (ok && h.bytes == pocket_game::kV3StateBytes)
            s.life = pet_life::Life{};
        if (ok && h.bytes <= pocket_game::kV4StateBytes)
            new (&s.progress) pet_progress::Progress();
    }
    if (ok)
        ok =
            ReadPayload(f, reinterpret_cast<uint8_t*>(&s), nullptr, h.bytes, h.magic == 0x34544550);
    fclose(f);
    return ok && h.checksum == pet_game::Checksum(&s, h.bytes);
}
bool ReadV3(const char* path, State& s) {
    return ReadSlot(path, s, 0x33544550) && pocket_game::Valid(s);
}
bool WriteSlot(const char* path, const State& s) {
    errno = 0;
    Header h{0x34544550, sizeof(s), s.old.revision, pet_game::Checksum(&s, sizeof(s))};
    FILE* f = fopen(path, "wb");
    char buffer[512];
    bool ok =
        f && setvbuf(f, buffer, _IOFBF, sizeof(buffer)) == 0 && fwrite(&h, sizeof(h), 1, f) == 1;
    auto* bytes = reinterpret_cast<const uint8_t*>(&s);
    for (size_t offset = 0; ok && offset < sizeof(s);) {
        bool zero = bytes[offset] == 0;
        size_t n = 1;
        while (n < 128 && offset + n < sizeof(s) && (bytes[offset + n] == 0) == zero)
            ++n;
        ok = fputc((zero ? 128 : 0) | (n - 1), f) != EOF;
        if (ok && !zero)
            ok = fwrite(bytes + offset, 1, n, f) == n;
        offset += n;
    }
    if (f) {
        if (fflush(f))
            ok = false;
        if (fclose(f))
            ok = false;
    }
    if (!ok && !errno)
        errno = EIO;
    return ok;
}
// Compare the closed file against the snapshot without allocating another large State.
bool VerifySlot(const char* path, const State& s) {
    errno = 0;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    Header h{};
    bool ok = fread(&h, sizeof(h), 1, f) == 1 && (h.magic == 0x33544550 || h.magic == 0x34544550) &&
              h.bytes == sizeof(s) && h.revision == s.old.revision &&
              h.checksum == pet_game::Checksum(&s, sizeof(s));
    auto* bytes = reinterpret_cast<const uint8_t*>(&s);
    ok = ok && ReadPayload(f, nullptr, bytes, sizeof(s), h.magic == 0x34544550);
    if (fclose(f))
        ok = false;
    if (!ok && !errno)
        errno = EIO;
    return ok;
}
bool PersistSlot(const char* path, const State& snapshot) {
    // Deleted pages are not writable until erased. Reserve room before opening
    // the older slot, including index/GC relocation overhead. Each GC call is
    // bounded by the SDK, and only this low-priority save task does the work.
    int stage = 1;
    bool prepared = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        int result = esp_spiffs_gc("storage", EncodedSize(snapshot) + 8192);
        ctx.last_gc_result = result;
        if (result == ESP_OK) {
            prepared = true;
            break;
        }
        if (result != ESP_ERR_NOT_FINISHED)
            break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!prepared)
        errno = ENOSPC;
    bool written = false, verified = false;
    if (prepared) {
        stage = 2;
        written = WriteSlot(path, snapshot);
    }
    if (written) {
        stage = 3;
        verified = VerifySlot(path, snapshot);
    }
    if (verified) {
        ctx.saved = snapshot.old.revision;
        ctx.save_fault = false;
        return true;
    }
    ctx.last_save_errno = errno ? errno : EIO;
    ctx.last_save_stage = stage;
    ++ctx.errors;
    ctx.save_fault = true;
    return false;
}
void SaveTask(void*) {
    auto* snapshot =
        static_cast<State*>(heap_caps_malloc(sizeof(State), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!snapshot) {
        ++ctx.errors;
        ctx.last_save_errno = ENOMEM;
        ctx.save_fault = true;
        vTaskDelete(nullptr);
        return;
    }
    int slot = -1;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(ctx.save_fault ? 2000 : 350));
        {
            std::lock_guard<std::recursive_mutex> l(ctx.mutex);
            if (!ctx.storage || ctx.saved == ctx.state->old.revision)
                continue;
            if (slot < 0) {
                bool a =
                    ReadV3("/data/pet3-a.bin", *snapshot) && snapshot->old.revision == ctx.saved;
                slot = a ? 1 : 0;
            }
            *snapshot = *ctx.state;
            // The prompt belongs to this UI session. A concurrent pet save must
            // not resurrect an unanswered question or cause a cleanup on boot.
            snapshot->old.pending = 0;
            snapshot->old.pending_word = 0;
            snapshot->old.pending_kind = 0;
            snapshot->old.question_seed = 0;
        }
        if (PersistSlot(slot ? "/data/pet3-b.bin" : "/data/pet3-a.bin", *snapshot)) {
            slot = 1 - slot;
        }
    }
}
std::string ReadText(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return {};
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    if (n < 0 || size_t(n) > vocab_bank::kUploadLimit) {
        fclose(f);
        return {};
    }
    std::string s(n, '\0');
    bool ok = fread(s.data(), 1, n, f) == size_t(n);
    fclose(f);
    if (!ok)
        return {};
    return s;
}
bool ParseWords(const std::string& json, std::vector<Word>& result) {
    return vocab_bank::Parse(json, result);
}
int Find(uint32_t id) { return vocab_bank::Find(ctx.words, ctx.word_ids, id); }
// Word order changes on import. Rebuild from stable IDs once, then index only
// the newly appended memory records. Per-question selection stays linear.
void IndexWords(bool reset = false) {
    auto& s = ctx.state->old;
    if (reset || ctx.word_ids.size() != ctx.words.size() || ctx.indexed_records > s.memory_count) {
        ctx.word_ids = vocab_bank::SortedIds(ctx.words);
        for (auto& w : ctx.words)
            w.memory = -1;
        ctx.indexed_records = 0;
        ctx.stats_revision = 0;
    }
    while (ctx.indexed_records < s.memory_count) {
        int k = ctx.indexed_records++;
        if (s.memories[k].direction)
            continue;
        int i = Find(s.memories[k].id);
        if (i >= 0)
            ctx.words[i].memory = k;
        ctx.stats_revision = 0;
    }
}
const vocab_bank::Stats& VocabStats() {
    auto& s = *ctx.state;
    IndexWords();
    if (ctx.stats_revision && ctx.stats_revision == s.old.revision)
        return ctx.group_stats;
    ctx.group_stats = {};
    for (const auto& w : ctx.words) {
        const int k = w.memory;
        bool seen = k >= 0 && !pocket_game::Fresh(s.old.memories[k]);
        for (int g = 0; g < 5; ++g) {
            if (!vocab_bank::InGroup(w, g))
                continue;
            auto& st = ctx.group_stats[g];
            ++st.total;
            st.seen += seen;
            st.passed += seen && s.progress.passed[k];
        }
    }
    ctx.stats_revision = s.old.revision;
    return ctx.group_stats;
}
int ChapterPassed() {
    IndexWords();
    auto& p = ctx.state->progress;
    int count = 0;
    for (uint32_t j = 0; j < p.chapter_count; ++j) {
        int i = Find(p.chapter[j]);
        if (i >= 0 && ctx.words[i].memory >= 0)
            count += p.passed[ctx.words[i].memory];
    }
    return count;
}
void Prepare() {
    auto& s = ctx.state->old;
    ctx.word = Find(s.pending_word);
    if (ctx.word < 0) {
        s.pending = 0;
        s.pending_word = 0;
        Say("词包已经更新，请重新开始。", Cover);
        return;
    }
    uint32_t seed = s.question_seed ? s.question_seed : 1;
    auto rand = [&]() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    };
    ctx.answer = rand() % 4;
    for (int j = 0; j < 4; j++) {
        if (j == ctx.answer) {
            ctx.options[j] = ctx.word;
            continue;
        }
        int i = rand() % ctx.words.size();
        // Fall back to the full pack only for a group with fewer than four
        // distinct translations. The first pass keeps distractors on topic.
        size_t count = ctx.words.size();
        for (size_t n = 0; n < 2 * count; n++) {
            bool used = (n < count && !vocab_bank::InGroup(ctx.words[i], ctx.study_group)) ||
                        ctx.words[i].zh == ctx.words[ctx.word].zh;
            for (int k = 0; k < j; k++)
                used |= ctx.words[ctx.options[k]].zh == ctx.words[i].zh;
            if (!used)
                break;
            i = (i + 1) % ctx.words.size();
        }
        ctx.options[j] = i;
    }
    Enter(Quiz);
}
// Pick independently within each pool. A large review backlog must never outscore
// every unseen word, and future reviews are available only by explicit opt-in.
int ChooseWord(uint32_t now) {
    using pocket_game::StudyKind;
    auto& state = *ctx.state;
    auto& s = state.old;
    auto& info = ctx.study;
    info = {};
    IndexWords();
    int fresh = -1, due = -1, retry = -1, extra = -1, extra_score = -1;
    uint32_t oldest_due = UINT32_MAX, oldest_retry = UINT32_MAX;
    for (int i = 0; i < int(ctx.words.size()); ++i) {
        const auto& w = ctx.words[i];
        if (!vocab_bank::InGroup(w, ctx.study_group))
            continue;
        auto* m = w.memory < 0 ? nullptr : &s.memories[w.memory];
        if (!m || pocket_game::Fresh(*m)) {
            if (!m && s.memory_count >= pet_game::kWordCapacity)
                continue;
            ++info.remaining_new;
            if (pet_game::Random(s) % info.remaining_new == 0)
                fresh = i;
            continue;
        }
        int k = m - s.memories;
        info.passed_count += state.progress.passed[k];
        if (state.retry[k]) {
            ++info.remaining_retry;
            if (i < int(ctx.retry_asked.size()) && ctx.retry_asked[i])
                continue;
            if ((state.sequence >= state.retry[k] || pocket_game::Due(*m, now)) &&
                state.retry[k] <= oldest_retry) {
                retry = i;
                oldest_retry = state.retry[k];
            }
        } else if (pocket_game::Due(*m, now)) {
            ++info.remaining_due;
            if (m->due <= oldest_due) {
                due = i;
                oldest_due = m->due;
            }
        } else if (ctx.practice && state.sequence - state.seen[k] >= uint32_t(ctx.round)) {
            // Prefer weaker memories, avoid repeats within a voluntary set.
            int score =
                (6 - m->stage + std::min<int>(5, m->failures)) * 16 + int(pet_game::Random(s) % 64);
            if (m->id == s.last_word)
                score = 0;
            if (score > extra_score) {
                extra_score = score;
                extra = i;
            }
        }
    }
    if (ctx.practice && ctx.round >= pocket_game::kPracticeLength)
        return -1;
    // Reserve the beginning of each three-question block for new material.
    // A missed retry waits for another session instead of looping indefinitely.
    if (fresh >= 0 && (ctx.round % 3 == 0 || (retry < 0 && (due < 0 || ctx.round % 3 != 2))))
        return fresh;
    if (retry >= 0 && (due < 0 || ctx.round % 3 != 2)) {
        info.kind = StudyKind::Retry;
        return retry;
    }
    if (due >= 0) {
        info.kind = StudyKind::Review;
        return due;
    }
    info.kind = StudyKind::Practice;
    return extra;
}
void ClearQuestion(bool migrate = false) {
    auto& s = ctx.state->old;
    if (s.pending || s.pending_word) {
        s.pending = 0;
        s.pending_word = 0;
        if (migrate)
            pet_game::Changed(s);
    }
    ctx.word = -1;
}
void NextQuestion() {
    auto& s = ctx.state->old;
    uint32_t now = Now();
    pocket_game::AnchorStudy(*ctx.state, now);
    int best = ChooseWord(now);
    if (best < 0) {
        ClearQuestion();
        Enter(Result);
        return;
    }
    s.pending = 1;
    s.pending_word = ctx.words[best].id;
    int slot = ctx.words[best].memory;
    auto memory = slot < 0 ? nullptr : &s.memories[slot];
    s.pending_kind = 0;
    if (memory && memory->stage) {
        auto kinds = ctx.state->progress.kinds[memory - s.memories];
        // Require successful recall in both directions before awarding the badge.
        s.pending_kind = kinds == 1 ? 1 : kinds == 2 ? 0 : memory->stage % 2;
    }
    pocket_game::StudyProgress(*ctx.state, ctx.study, s.pending_word, now);
    s.first_try = 1;
    s.question_seed = pet_game::Random(s);
    Prepare();
}
void StartRound(bool practice) {
    ClearQuestion();
    ctx.practice = practice;
    ctx.retry_asked.assign(ctx.words.size(), false);
    ctx.feature = 0;
    ctx.round = ctx.correct = ctx.earned = 0;
    ctx.wrong.clear();
    NextQuestion();
}
void StartRound(int group = 0) {
    ctx.study_group = std::clamp(group, 0, 4);
    ctx.study_total = VocabStats()[ctx.study_group].total;
    StartRound(false);
}
void BuildExplanation() {
    ctx.explanations.clear();
    auto& w = ctx.words[ctx.word];
    ctx.explanations.push_back({"正确含义", w.en, w.zh, {}});
    auto add = [&](const std::string& title, const std::string& text) {
        auto rows = Wrap(text);
        for (size_t i = 0; i < rows.size(); i += 3)
            ctx.explanations.push_back(
                {title, "", "",
                 std::vector<std::string>(rows.begin() + i,
                                          rows.begin() + std::min(i + 3, rows.size()))});
    };
    add("记忆小提示", w.ex.empty() ? "词包没有提供解释。可以通过网页补充。" : w.ex.c_str());
    auto& p = ctx.words[ctx.options[ctx.picked]];
    ctx.explanations.push_back({"刚才选的是", p.en, p.zh, {}});
    if (!w.eg.empty())
        add("读一读", w.eg);
    if (!w.tr.empty())
        add("中文意思", w.tr);
    ctx.ex_page = 0;
}
void Answer(int i) {
    if (!ctx.state->old.pending)
        return;
    ctx.picked = i;
    bool correct = i == ctx.answer;
    auto before_coins = ctx.state->old.coins;
    uint32_t now = Now(), id = ctx.words[ctx.word].id;
    bool earned = pocket_game::Answer(*ctx.state, id, correct, now);
    auto& info = ctx.study;
    bool was_passed = info.passed;
    info.next_days = 0;
    pocket_game::StudyProgress(*ctx.state, info, id, now);
    info.just_passed = info.passed && !was_passed;
    info.passed_count += info.just_passed;
    if (info.kind == pocket_game::StudyKind::New)
        --info.remaining_new;
    if (info.kind == pocket_game::StudyKind::Review)
        --info.remaining_due;
    if (info.kind == pocket_game::StudyKind::Retry) {
        --info.remaining_retry;
        if (ctx.word < int(ctx.retry_asked.size()))
            ctx.retry_asked[ctx.word] = true;
    }
    if (!correct)
        ++info.remaining_retry;
    ++ctx.round;
    if (correct) {
        ++ctx.correct;
        auto gain = ctx.state->old.coins - before_coins;
        ctx.earned += gain;
        ctx.message = earned ? "+" + std::to_string(gain) + " 鱼币" : "答对了";
        ctx.proud_until = Ms() + 20000;
        ctx.started = Ms();
        QueueSound(1);
        Enter(Correct);
    } else {
        if (std::find(ctx.wrong.begin(), ctx.wrong.end(), ctx.word) == ctx.wrong.end())
            ctx.wrong.push_back(ctx.word);
        BuildExplanation();
        QueueSound(4);
        Enter(Explain);
    }
}
struct Step {
    int pose, ms;
};
const Step feed[] = {{0, 220}, {2, 450}, {3, 450}, {4, 320},
                     {3, 150}, {4, 320}, {5, 700}, {0, 300}},
           pet[] = {{0, 220}, {6, 480}, {1, 170}, {6, 540}, {5, 450}, {0, 350}},
           sleep[] = {{8, 700}, {1, 250}, {9, 2100}, {1, 200}, {0, 350}},
           dress[] = {{10, 500}, {0, 160}, {10, 450}, {11, 700}, {0, 350}},
           happy[] = {{0, 180}, {7, 350}, {5, 200}, {7, 350}, {5, 600}};
int Pose(int action, int elapsed) {
    const Step* a = feed;
    int n = 8;
    if (action == 1) {
        a = pet;
        n = 6;
    }
    if (action == 2) {
        a = sleep;
        n = 5;
    }
    if (action == 3) {
        a = dress;
        n = 5;
    }
    if (action == 4) {
        a = happy;
        n = 5;
    }
    if (action == 5) {
        a = happy;
        n = 5;
    }
    for (int i = 0; i < n; i++) {
        if (elapsed < a[i].ms)
            return a[i].pose;
        elapsed -= a[i].ms;
    }
    return -1;
}
void ActionStart(int action, View back = Interact) {
    ctx.action = action;
    ctx.action_return = back;
    ctx.started = Ms();
    QueueSound(action == 3 ? 3 : 2);
    Enter(Action);
}
constexpr const char* book_names[] = {"全部单词", "少儿起步", "少儿进阶", "KET 核心", "拓展词汇"};
std::string BookPercent(int passed, int total) {
    if (total <= 0)
        return "--";
    int rate = std::clamp(passed, 0, total) * 100 / total;
    return passed > 0 && rate == 0 ? "<1%" : std::to_string(rate) + "%";
}
struct WordMedal {
    const char* name;
    int value, target, reward;
    bool earned, collected;
};
constexpr int kMedalCount = 24;
WordMedal Medal(int i) {
    static constexpr int steps[] = {10,50,100,250,500,1000,1500,2000,1,10,50,100,250,500,1000,2000};
    static constexpr const char* titles[] = {
        "初次下水","贝壳口袋","百词小船","珊瑚花园","五百次相遇","千词海湾","海图收藏家","两千词远航",
        "第一颗珍珠","十颗珍珠","海豚伙伴","百词小船长","星光灯塔","深海探险家","千词领航员","鲸海大师",
        "起步半程","起步满星","进阶半程","进阶满星","KET 半程","KET 满星","拓展半程","拓展满星"};
    const auto& st = VocabStats()[i < 16 ? 0 : 1 + (i - 16) / 2];
    const int n = i < 8 ? st.seen : st.passed;
    const int goal = i < 16 ? steps[i] : (i % 2 ? st.total : (st.total + 1) / 2);
    int reward = i < 8 ? 5 + 2 * i : i < 16 ? 10 + 5 * (i - 8) : i % 2 ? 60 : 25;
    return {titles[i], n, goal, reward, goal > 0 && n >= goal,
            bool(ctx.state->life.achievements & (uint32_t(1) << (i + 8)))};
}
int NextMedal() {
    int next = -1;
    for (int i = 0; i < kMedalCount; ++i) {
        auto m = Medal(i);
        if (!m.collected && m.earned)
            return i;
        if (!m.collected && next < 0)
            next = i;
    }
    return std::max(0, next);
}
void Back() {
    switch (ctx.view) {
        case Quiz:
        case Correct:
        case Explain:
        case Result:
            ClearQuestion();
            if (ctx.remote_parent == WordBook) {
                ctx.feature = 4;
                Enter(WordBook);
            } else
                Enter(Cover);
            return;
        case Home:
            return;
        case Cover:
            Enter(Home);
            return;
        case Interact:
            Enter(Home);
            return;
        case Action:
            Enter(ctx.action == 3 ? Wardrobe : ctx.action_return);
            return;
        case CareMenu:
        case PlayMenu:
            Enter(Interact);
            return;
        case GrowthMenu:
            Enter(Cover);
            return;
        case WordBook:
        case WordBadges:
            ctx.remote_parent = Cover;
            Enter(GrowthMenu);
            return;
        case TripMenu:
            Enter(GrowthMenu);
            return;
        case Vitals:
        case GrowthInfo:
        case Achievements:
        case Collection:
            Enter(GrowthMenu);
            return;
        case LunchGame:
        case TideGame:
        case MemoryGame:
        case ReactGame:
        case GuessGame:
            Enter(PlayMenu);
            return;
        case TripReport:
            Enter(TripMenu);
            return;
        case BoardingConfirm:
            Enter(GrowthMenu);
            return;
        case EndView:
            Enter(Home);
            return;
        case RestartConfirm:
            Enter(EndView);
            return;
        case Play:
            Enter(Interact);
            return;
        case Wardrobe:
            Enter(ctx.wardrobe_parent);
            return;
        case Buy:
        case OutfitInfo:
            Enter(Wardrobe);
            return;
        case Message:
            Enter(ctx.parent);
            return;
        default:
            Enter(Cover);
            return;
    }
}
}  // namespace
void Init() {
    auto memory = heap_caps_malloc(sizeof(State), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!memory)
        return;
    ctx.state = new (memory) State();
    size_t total = 0, used = 0;
    ctx.storage = esp_spiffs_info("storage", &total, &used) == ESP_OK;
    auto other =
        static_cast<State*>(heap_caps_malloc(sizeof(State), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    bool a = ReadV3("/data/pet3-a.bin", *ctx.state),
         b = other && ReadV3("/data/pet3-b.bin", *other);
    if (b && (!a || other->old.revision > ctx.state->old.revision))
        *ctx.state = *other;
    if (a || b)
        ctx.saved = ctx.state->old.revision;
    else {
        new (ctx.state) State();
        bool la = ReadSlot("/data/pet-a.bin", ctx.state->old, 0x31544550) &&
                  pet_game::Valid(ctx.state->old);
        bool lb = other && ReadSlot("/data/pet-b.bin", other->old, 0x31544550) &&
                  pet_game::Valid(other->old);
        if (lb && (!la || other->old.revision > ctx.state->old.revision))
            ctx.state->old = other->old;
        if (!la && !lb) {
            new (&ctx.state->old) pet_game::State();
            ctx.state->old.coins = 60;
            ctx.state->old.hunger = 65;
            ctx.state->old.seed = esp_random() | 1;
        }
        pocket_game::Migrate(*ctx.state);
        auto day = pocket_game::Day(Now());
        for (int i = 0; i < ctx.state->old.memory_count; i++)
            if (ctx.state->old.memories[i].successes)
                ctx.state->reward_day[i] = day ? day : UINT32_MAX;
    }
    if (other)
        heap_caps_free(other);
    if (!ctx.state->life.version) {
        pet_life::Init(ctx.state->life);
        ctx.state->life.last_utc = Now();
        pet_game::Changed(ctx.state->old);
    }
    ctx.life_tick_ms = Ms();
    bool built_in = false;
    if (!ParseWords(ReadText("/data/pet-words.json"), ctx.words)) {
        ctx.words.clear();
        if (!ParseWords(ReadText("/data/pet-words.old"), ctx.words)) {
            built_in = true;
            vocab_bank::LoadStarter(ctx.words);
        }
    }
    if (!ctx.state->progress.version) {
        auto& p = ctx.state->progress;
        new (&p) pet_progress::Progress();
        p.version = 1;
        p.chapter_count = std::min<size_t>(ctx.words.size(), pet_game::kWordCapacity);
        for (uint32_t i = 0; i < p.chapter_count; ++i)
            p.chapter[i] = ctx.words[i].id;
        pet_game::Changed(ctx.state->old);
    }
    // Freeze the original chapter before appending optional vocabulary on every
    // boot. Updates extend the active pool without moving the level-100 goal.
    vocab_bank::Extend(ctx.words, built_in);
    IndexWords(true);
    ctx.study_total = int(ctx.words.size());
    pocket_game::RepairStudy(*ctx.state);
    // Old releases retained a pending drill even when leaving the lesson.
    // It was never answered; preserve all recorded answers, discard only the prompt.
    ClearQuestion(true);
    pocket_game::AnchorStudy(*ctx.state, Now());
    if (xTaskCreate(SaveTask, "pet_save", 4096, nullptr, 1, nullptr) != pdPASS) {
        ++ctx.errors;
        ctx.last_save_errno = ENOMEM;
        ctx.save_fault = true;
    }
}
void Open() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    ctx.feature = 0;
    Enter(Home);
}
void Return() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    Enter(ctx.remote_parent);
}
uint32_t Revision() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    return ctx.ui_revision;
}
int TakeRequest() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    int r = ctx.request;
    ctx.request = 0;
    return r;
}
int TakeSound() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    while (ctx.sound_count) {
        int i = ctx.sound_head;
        ctx.sound_head = (i + 1) % 8;
        --ctx.sound_count;
        if (Ms() - ctx.sound_time[i] <= 2000)
            return ctx.sounds[i];
        ++ctx.sound_dropped;
    }
    return 0;
}
bool SoundPending() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    return ctx.sound_count > 0;
}
bool BOccupied() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    return ctx.view == Quiz || ctx.view == MemoryGame || ctx.view == ReactGame ||
           ctx.view == GuessGame || ctx.view == Play;
}
void PauseUi(bool paused) {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (paused == ctx.paused)
        return;
    if (paused)
        ctx.paused_at = Ms();
    else {
        auto dt = Ms() - ctx.paused_at;
        ctx.started += dt;
        ctx.play_wait += dt;
    }
    ctx.paused = paused;
}
int Outfit() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    return ctx.state ? ctx.state->old.outfit : 0;
}
bool AtHome() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    return ctx.view == Home;
}
void QueueKey(uint8_t key) { ctx.queued_key = key; }
void OpenBoarding() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    Enter(BoardingConfirm);
}
void StartMiniGame(View view) {
    auto& life = ctx.state->life;
    if (!pet_life::Available(life) || life.sleeping || life.energy < 10) {
        Say("先看看状态，让她休息或结束托管再玩吧。", PlayMenu);
        return;
    }
    ctx.play_round = ctx.play_score = ctx.game_pos = 0;
    ctx.game_length = 2;
    ctx.game_show = true;
    ctx.started = Ms();
    for (int& x : ctx.game_seq)
        x = pet_game::Random(ctx.state->old) % 4;
    ctx.play_target = pet_game::Random(ctx.state->old) % 4;
    ctx.game_number = 1 + pet_game::Random(ctx.state->old) % 9;
    if (view == GuessGame)
        ctx.play_target = 1 + pet_game::Random(ctx.state->old) % 9;
    if (view == LunchGame)
        ctx.lunch.Start(pet_game::Random(ctx.state->old));
    if (view == TideGame) {
        ctx.tide = {};
        ctx.tide.seed = pet_game::Random(ctx.state->old) % 3;
    }
    Enter(view);
}
void FinishMiniGame(bool won) {
    if (!pet_life::Play(ctx.state->life, Now(), won)) {
        Say("她现在需要休息，先照顾她吧。", PlayMenu);
        return;
    }
    ++ctx.state->plays;
    ctx.state->affection = std::min<uint32_t>(99, ctx.state->affection + (won ? 2 : 1));
    pet_game::Changed(ctx.state->old);
    Say(won ? "配合成功！心情增加，精力消耗了四点。" : "下次再试！陪伴也会让她开心。", PlayMenu);
    QueueSound(won ? 3 : 2);
}
void Tick() {
    auto key = ctx.queued_key.exchange(0);
    if (key)
        Key(key);
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (!ctx.state)
        return;
    if (Ms() - ctx.life_tick_ms >= 1000) {
        uint32_t delta = (Ms() - ctx.life_tick_ms) / 1000;
        ctx.life_tick_ms += delta * 1000;
        const auto now = Now();
        if (now && !ctx.study_clock_valid)
            pocket_game::AnchorStudy(*ctx.state, now);
        ctx.study_clock_valid = now != 0;
        if (pet_life::Advance(ctx.state->life, ctx.state->old.hunger, delta, now))
            pet_game::Changed(ctx.state->old);
    }
    if (ctx.paused)
        return;
    if (ctx.view == Correct && Ms() - ctx.started >= 1250)
        NextQuestion();
    if (ctx.view == Action && Pose(ctx.action, Ms() - ctx.started) < 0)
        Enter(ctx.action == 3 ? Wardrobe : ctx.action_return);
    if (ctx.view == MemoryGame && ctx.game_show &&
        Ms() - ctx.started >= ctx.game_length * 650 + 500) {
        ctx.game_show = false;
        ctx.game_pos = 0;
        ++ctx.ui_revision;
    }
    if (ctx.view == ReactGame && Ms() - ctx.started >= 2400) {
        if (++ctx.play_round >= 5)
            FinishMiniGame(ctx.play_score >= 3);
        else {
            ctx.play_target = pet_game::Random(ctx.state->old) % 4;
            ctx.started = Ms();
            ++ctx.ui_revision;
        }
    }
}
bool Key(uint8_t key) {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (!ctx.state)
        return true;
    if (key == 16 || (key == 8 && ctx.view != Home && !BOccupied())) {
        Back();
        return true;
    }
    auto& s = ctx.state->old;
    int k = key == 4 ? 0 : key == 8 ? 1 : key == 2 ? 2 : key == 1 ? 3 : -1;
    if (k < 0)
        return true;
    if (ctx.view == Interact || ctx.view == CareMenu || ctx.view == PlayMenu ||
        ctx.view == GrowthMenu || ctx.view == TripMenu) {
        int count = ctx.view == GrowthMenu ? 8 : 4;
        if (k >= 2) {
            ctx.selected = (ctx.selected + (k == 2 ? count - 1 : 1)) % count;
            ++ctx.ui_revision;
            return true;
        }
        if (k != 0)
            return true;
        k = ctx.selected;
    }
    if (ctx.view == Home) {
        if (k == 0) {
            if (ctx.state->life.ended)
                Enter(EndView);
            else if (ctx.state->life.boarding)
                SetBoarding(false);
            else
                Enter(Interact);
        } else if (k == 1)
            Enter(Cover);
    } else if (ctx.view == Cover) {
        if (k >= 2) {
            ctx.feature = (ctx.feature + (k == 2 ? 4 : 1)) % 5;
            ++ctx.ui_revision;
        } else if (k == 0) {
            ctx.remote_parent = Cover;
            switch (ctx.feature) {
                case 0:
                    StartRound();
                    break;
                case 3:
                    ctx.wardrobe = s.outfit;
                    ctx.wardrobe_parent = Cover;
                    Enter(Wardrobe);
                    break;
                case 1:
                    ctx.request = 3;
                    break;
                case 2:
                    ctx.request = 4;
                    break;
                case 4:
                    Enter(GrowthMenu);
                    break;
            }
        }
    } else if (ctx.view == Interact) {
        ctx.ex_page = 0;
        if (k == 0) {
            int result = pet_life::Care(*ctx.state, 0, Now());
            if (result > 0) {
                pet_game::Changed(s);
                ctx.full_until = Ms() + 30000;
                ActionStart(0, Home);
            } else
                Say(result == 0 ? "已经吃饱啦，留点给明天。"
                                : "她正在休息、托管或出游，稍后再喂吧。",
                    Interact);
        } else if (k == 3) {
            ctx.remote_parent = Interact;
            ctx.request = 2;
        } else
            Enter(k == 1 ? PlayMenu : CareMenu);
    } else if (ctx.view == CareMenu) {
        if (k == 3) {
            ctx.wardrobe_parent = CareMenu;
            ctx.wardrobe = s.outfit;
            Enter(Wardrobe);
            return true;
        }
        int choice = k + 1;
        int result = pet_life::Care(*ctx.state, choice, Now());
        if (result > 0) {
            pet_game::Changed(s);
            ActionStart(choice == 1 ? 5 : choice == 2 ? 2 : 4, Home);
        } else
            Say(result == -2  ? "先喂饭和清洁，再帮她恢复。"
                : result < 0  ? "托管、出游或结束期间不能照料。"
                : choice == 0 ? "已经吃饱了，不用再喂。"
                : choice == 1 ? "已经很干净啦。"
                              : "目前身体舒服，不需要恢复。",
                CareMenu);
    } else if (ctx.view == PlayMenu) {
        if (k == 0) {
            if (pet_life::Play(ctx.state->life, Now(), false, true)) {
                ctx.state->affection = std::min<uint32_t>(99, ctx.state->affection + 1);
                pet_game::Changed(s);
                ActionStart(1, PlayMenu);
            } else
                Say("她现在需要休息，或正在外面。", PlayMenu);
        } else if (k == 3)
            Say("做便当要挑两样不同食材，预算五点。送信时观察潮水，C/"
                "D选路，A前进；亮着的路能避浪。",
                PlayMenu);
        else
            StartMiniGame(k == 1 ? LunchGame : TideGame);
    } else if (ctx.view == GrowthMenu) {
        ctx.ex_page = 0;
        ctx.book_group = 0;
        if (k == 1)
            ctx.badge = NextMedal();
        Enter(k == 0   ? WordBook
              : k == 1 ? WordBadges
              : k == 2 ? GrowthInfo
              : k == 3 ? Vitals
              : k == 4 ? Achievements
              : k == 5 ? Collection
              : k == 6 ? TripMenu
                       : BoardingConfirm);
    } else if (ctx.view == WordBook) {
        if (k >= 2) {
            ctx.book_group = (ctx.book_group + (k == 2 ? 4 : 1)) % 5;
            ++ctx.ui_revision;
        } else if (k == 0 && VocabStats()[ctx.book_group].total) {
            ctx.remote_parent = WordBook;
            StartRound(ctx.book_group);
        }
    } else if (ctx.view == WordBadges) {
        if (k >= 2) {
            ctx.badge = (ctx.badge + (k == 2 ? kMedalCount - 1 : 1)) % kMedalCount;
            ++ctx.ui_revision;
        } else if (k == 0) {
            auto medal = Medal(ctx.badge);
            if (medal.earned && !medal.collected) {
                ctx.state->life.achievements |= uint32_t(1) << (8 + ctx.badge);
                pet_game::AddCoins(s, medal.reward);
                pet_game::Changed(s);
                QueueSound(3);
                ++ctx.ui_revision;
            } else if (medal.collected)
                ctx.badge = NextMedal();
        }
    } else if (ctx.view == Vitals || ctx.view == Collection) {
        if (k >= 2)
            ctx.ex_page = std::max(0, ctx.ex_page + (k == 2 ? -1 : 1));
    } else if (ctx.view == GrowthInfo) {
        if (k == 0) {
            if (pet_progress::Upgrade(*ctx.state)) {
                QueueSound(3);
                ctx.proud_until = Ms() + 20000;
            } else
                Say("经验、鱼币和单词通过率都达到要求，才可以升级。LV100要完成本章全部单词。",
                    GrowthInfo);
        }
        if (k == 1)
            Enter(BoardingConfirm);
        if (k >= 2)
            ctx.ex_page = std::max(0, ctx.ex_page + (k == 2 ? -1 : 1));
    } else if (ctx.view == Achievements) {
        if (k >= 2)
            ctx.ex_page = (ctx.ex_page + (k == 2 ? 7 : 1)) % 8;
        uint32_t bit = 1u << ctx.ex_page;
        if (k == 0 && (pet_life::UnlockedAchievements(*ctx.state) & bit) &&
            !(ctx.state->life.achievements & bit)) {
            ctx.state->life.achievements |= bit;
            pet_game::AddCoins(s, 5);
            pet_game::Changed(s);
            QueueSound(3);
        }
    } else if (ctx.view == BoardingConfirm && k == 0) {
        SetBoarding(!ctx.state->life.boarding);
    } else if (ctx.view == TripMenu) {
        if (ctx.state->life.gift && !ctx.state->life.trip_end)
            Enter(TripReport);
        else if (pet_life::Depart(ctx.state->life, k, pet_game::Random(s))) {
            pet_game::Changed(s);
            Enter(Home);
        } else
            Say("地点随成长解锁。出游要有精力，且不能正在睡觉、托管或等待收礼。", TripMenu);
    } else if (ctx.view == TripReport && k == 0) {
        if (pet_life::Collect(ctx.state->life, Now())) {
            pet_game::Changed(s);
            QueueSound(3);
            Enter(Home);
        }
    } else if (ctx.view == LunchGame) {
        auto& g = ctx.lunch;
        if (k >= 2)
            g.selection = (g.selection + (k == 2 ? 2 : 1)) % 3;
        if (k == 0 && g.Pick() && g.count == 2) {
            bool match = g.Matched();
            FinishMiniGame(match);
            s.hunger = std::min(100, int(s.hunger) + 15);
            pet_game::Changed(s);
            ctx.message = match ? "咔嚓！是我想吃的味道。便当吃光啦，肚子更饱、心情也变好了。"
                                : "两样食材装好啦！下次试试她想要的口味，便当也能填饱肚子。";
        }
    } else if (ctx.view == TideGame) {
        auto& g = ctx.tide;
        int64_t elapsed = Ms() - ctx.started;
        if (k >= 2)
            g.lane = (g.lane + (k == 2 ? 2 : 1)) % 3;
        if (k == 0) {
            bool moved = g.Advance(elapsed);
            if (g.steps >= 6) {
                FinishMiniGame(true);
                ctx.message = "信送到啦！沿路捡到" + std::to_string(g.shells) +
                              "枚贝壳。小鲸喜欢这次冒险，心情增加了。";
            } else if (moved)
                QueueSound(2);
        }
    } else if (ctx.view == MemoryGame && !ctx.game_show) {
        if (k != ctx.game_seq[ctx.game_pos])
            FinishMiniGame(false);
        else if (++ctx.game_pos >= ctx.game_length) {
            if (ctx.game_length >= 4)
                FinishMiniGame(true);
            else {
                ++ctx.game_length;
                ctx.game_show = true;
                ctx.game_pos = 0;
                ctx.started = Ms();
                ++ctx.ui_revision;
            }
        }
    } else if (ctx.view == ReactGame) {
        if (k == ctx.play_target)
            ++ctx.play_score;
        if (++ctx.play_round >= 5)
            FinishMiniGame(ctx.play_score >= 3);
        else {
            ctx.play_target = pet_game::Random(s) % 4;
            ctx.started = Ms();
            ++ctx.ui_revision;
        }
    } else if (ctx.view == GuessGame) {
        if (k == 3)
            Say("猜下一个数字更大、更小或一样。数字范围一到九，共五轮。", GuessGame);
        else {
            if ((k == 0 && ctx.play_target > ctx.game_number) ||
                (k == 1 && ctx.play_target < ctx.game_number) ||
                (k == 2 && ctx.play_target == ctx.game_number))
                ++ctx.play_score;
            ctx.game_number = ctx.play_target;
            ctx.play_target = 1 + pet_game::Random(s) % 9;
            if (++ctx.play_round >= 5)
                FinishMiniGame(ctx.play_score >= 3);
        }
    } else if (ctx.view == EndView && k == 0)
        Enter(RestartConfirm);
    else if (ctx.view == RestartConfirm && k == 0) {
        pet_life::Restart(ctx.state->life, Now());
        s.hunger = 75;
        ctx.state->affection = 0;
        pet_game::Changed(s);
        Enter(Home);
    } else if (ctx.view == Play) {
        if (Ms() < ctx.play_wait)
            return true;
        if (k == ctx.play_target) {
            ++ctx.play_score;
            QueueSound(2);
        }
        ctx.play_wait = Ms() + 500;
        if (++ctx.play_round >= 3) {
            ctx.state->affection = std::min<uint32_t>(99u, ctx.state->affection + ctx.play_score);
            ++ctx.state->plays;
            pet_game::Changed(s);
            ActionStart(4);
        } else
            ctx.play_target = pet_game::Random(s) % 4;
    } else if (ctx.view == Quiz)
        Answer(k);
    else if (ctx.view == Explain) {
        if (k == 0)
            NextQuestion();
        if (k == 1)
            ctx.ex_page = 0;
        if (k >= 2) {
            int n = ctx.explanations.size();
            ctx.ex_page = (ctx.ex_page + (k == 2 ? n - 1 : 1)) % n;
        }
    } else if (ctx.view == Result) {
        if (k == 0)
            StartRound(true);
    } else if (ctx.view == Mistakes || ctx.view == Message || ctx.view == OutfitInfo) {
        if (k >= 2)
            ctx.ex_page = std::clamp(ctx.ex_page + (k == 2 ? -1 : 1), 0, 30);
    } else if (ctx.view == Wardrobe) {
        if (k >= 2)
            ctx.wardrobe = (ctx.wardrobe + (k == 2 ? pet_shop::count - 1 : 1)) % pet_shop::count;
        if (k == 0) {
            if (pet_shop::Owned(*ctx.state, ctx.wardrobe)) {
                pet_shop::Buy(*ctx.state, ctx.wardrobe);
                ActionStart(3);
            } else
                Enter(Buy);
        }
        if (k == 1) {
            ctx.ex_page = 0;
            Enter(OutfitInfo);
        }
    } else if (ctx.view == Buy && k == 0) {
        if (pet_shop::Buy(*ctx.state, ctx.wardrobe))
            ActionStart(3);
        else
            Say(s.coins < pet_shop::prices[ctx.wardrobe]
                    ? "还差 " + std::to_string(pet_shop::prices[ctx.wardrobe] - s.coins) +
                          " 鱼币，慢慢攒就好。"
                    : "她现在不能吃点心，睡醒或回家再来吧。",
                Wardrobe);
    } else if (ctx.view == SettingsView)
        ctx.request = 8 + k;
    return true;
}
void Draw(radio::Display& d, int64_t ms) {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (!ctx.state) {
        Info(d, "启动提示", {"存储内存不足。", "请重启设备。"});
        return;
    }
    auto& s = ctx.state->old;
    auto room = [&](int pose, int outfit = -1, bool night = false) {
        house_ui::Room(d, outfit < 0 ? s.outfit : outfit, pose);
    };
    switch (ctx.view) {
        case Home:
            house_ui::Standby(d, *ctx.state, ms,
                              ms < ctx.full_until    ? 4
                              : ms < ctx.proud_until ? 7
                                                     : 0);
            break;
        case Cover:
            house_ui::Cover(d, ctx.feature, s.outfit, ms);
            if (ctx.feature == 0) {
                const auto& all = VocabStats()[0];
                d.FillRect(13, 40, 86, 44, RGB(73, 102, 110));
                Text(d, 15, 42, "学过 " + std::to_string(all.seen), 15, cream);
                Text(d, 15, 65, "掌握 " + std::to_string(all.passed), 14, cream);
            }
            break;
        case Interact:
            house_ui::Menu(d, "陪她一会", {"喂饭", "一起玩", "照料", "聊聊天"}, ctx.selected,
                           s.outfit);
            break;
        case CareMenu:
            house_ui::Menu(
                d, "照顾小鲸",
                {"洗香香", ctx.state->life.sleeping ? "轻轻叫醒" : "去睡觉", "照顾身体", "换衣服"},
                ctx.selected, s.outfit);
            break;
        case PlayMenu:
            house_ui::Menu(d, "一起玩", {"摸摸头", "鱼粮便当", "潮汐送信", "玩法小贴士"},
                           ctx.selected);
            break;
        case GrowthMenu:
            house_ui::Menu(
                d, ctx.selected < 4 ? "成长手册  1/2" : "成长手册  2/2",
                {"单词进度", "单词勋章", "升级与进化", "当前状态", "生活成就", "旅行收藏", "出门探索",
                 ctx.state->life.boarding ? "接回小鲸" : "安心托管"},
                ctx.selected);
            break;
        case WordBook: {
            const int g = ctx.book_group;
            const auto& st = VocabStats()[g];
            d.FillScreen(cream);
            Top(d, book_names[g], std::to_string(g + 1) + "/5");
            auto lane = [&](int y, int count, const char* title, uint16_t color) {
                const auto percent = BookPercent(count, st.total);
                const auto ratio = std::to_string(count) + "/" + std::to_string(st.total);
                Text(d, 7, y, title, 14, color);
                Text(d, 41, y + 1, ratio, Width(ratio, 14) < 75 ? 14 : 13);
                Text(d, 153 - Width(percent, 13), y + 1, percent, 13, color);
                d.FillRect(8, y + 19, 144, 5, pale);
                if (count && st.total)
                    d.FillRect(8, y + 19, std::max(1, count * 144 / st.total), 5, color);
            };
            lane(31, st.seen, "学过", blue);
            lane(62, st.passed, "掌握", pink);
            Center(d, !st.total ? "本组暂无单词" : st.passed == st.total ? "全组已掌握！"
                    : "未学 " + std::to_string(st.total - st.seen) + "   在学 " +
                      std::to_string(st.seen - st.passed), 93, 13, blue);
            Foot(d, "C/D切换  A练习  B返回");
            break;
        }
        case WordBadges: {
            const int i = ctx.badge;
            auto m = Medal(i);
            d.FillScreen(cream);
            Top(d, "单词勋章", std::to_string(i + 1) + "/24");
            const auto color = (m.earned || m.collected) ? gold : lav;
            d.FillRect(17, 48, 7, 17, blue);
            d.FillRect(27, 48, 7, 17, pink);
            Circle(d, 25, 45, 13, color);
            Circle(d, 25, 45, 9, cream);
            Heart(d, 21, 41, m.earned || m.collected ? pink : lav);
            Text(d, 45, 31, m.name, 15);
            Text(d, 45, 52, std::string(i < 8 ? "学过 " : "掌握 ") + std::to_string(m.target) + " 词", 13, blue);
            Center(d, m.target ? std::to_string(std::min(m.target, m.value)) + " / " + std::to_string(m.target)
                               : "暂无对应词组", 73, 15);
            Center(d, m.collected ? "已领 " + std::to_string(m.reward) + " 鱼币"
                    : m.earned ? "A 领取 " + std::to_string(m.reward) + " 鱼币"
                               : "奖励 " + std::to_string(m.reward) + " 鱼币", 94, 13, pink);
            Foot(d, m.collected ? "C/D翻页  A下一枚  B返回" : "C/D 翻页    B 返回");
            break;
        }
        case Vitals: {
            auto& l = ctx.state->life;
            Info(d, "今天过得怎样",
                 {"饱食 " + std::to_string(s.hunger) + "/100",
                  "心情 " + std::to_string(l.joy) + "/100",
                  "精力 " + std::to_string(l.energy) + "/100",
                  "清洁 " + std::to_string(l.clean) + "/100",
                  "信任 " + std::to_string(l.trust) + "/100",
                  l.illness ? "身体：不太舒服" : "身体：舒服", pet_life::Need(l, s.hunger)},
                 ctx.ex_page);
            break;
        }
        case GrowthInfo: {
            auto& p = ctx.state->progress;
            uint32_t next = std::min<uint32_t>(100, p.level + 1),
                     passed = pet_progress::Passed(*ctx.state);
            uint32_t need = (p.chapter_count * pet_progress::RequiredPercent(next) + 99) / 100;
            Info(d, "成长 LV" + std::to_string(p.level),
                 {"经验 " + std::to_string(pet_progress::Xp(*ctx.state)) + " / " +
                      std::to_string(pet_progress::RequiredXp(next)),
                  "鱼币 " + std::to_string(s.coins) + " / " +
                      std::to_string(pet_progress::Price(p.level)),
                  "通过 " + std::to_string(passed) + " / " + std::to_string(p.chapter_count),
                  "本级需通过 " + std::to_string(need) + "词",
                  p.level == 100 ? "已毕业！进化篇待更新" : "A 升一级，B返回",
                  "全词通过才能到LV100", "每词至少三次间隔回想", "并通过两种题型",
                  "完成的是本章词包", "不等于完整KET词汇量"},
                 ctx.ex_page);
            break;
        }
        case Achievements: {
            auto& l = ctx.state->life;
            const char* requirements[] = {"完成三次喂食",     "完成三次清洁",  "赢得三次小游戏",
                                          "照料三个不同日期", "完成三次出游",  "收集六种纪念品",
                                          "练习过二十个词",   "成长为默契伙伴"};
            int i = ctx.ex_page % 8;
            Info(d, "成就 " + std::to_string(i + 1) + "/8",
                 {achievement_names[i], requirements[i],
                  l.achievements & (1u << i)                               ? "奖励已领取"
                  : pet_life::UnlockedAchievements(*ctx.state) & (1u << i) ? "A 领取5鱼币"
                                                                           : "还在努力中",
                  "C/D 查看其他成就"});
            break;
        }
        case Collection: {
            std::vector<std::string> rows;
            for (int i = 0; i < 12; ++i)
                rows.push_back(
                    std::string(ctx.state->life.collection & (1u << i) ? "已得 " : "未得 ") +
                    gifts[i]);
            Info(d,
                 "旅行收藏 " + std::to_string(pet_life::CountBits(ctx.state->life.collection)) +
                     "/12",
                 rows, ctx.ex_page);
            break;
        }
        case TripMenu: {
            auto& l = ctx.state->life;
            if (l.gift && !l.trip_end) {
                Info(d, "她回来了",
                     {"这次带了小纪念品", "按任意键看旅行报告", "同一礼物也值得珍藏"});
            } else if (l.trip_end) {
                Info(d, "正在探索",
                     {destinations[l.trip_id],
                      "还需约 " +
                          std::to_string(l.trip_end > l.age_minutes ? l.trip_end - l.age_minutes
                                                                    : 0) +
                          " 分钟",
                      "结束后再来收旅行报告"});
            } else {
                std::vector<std::string> names;
                for (int i = 0; i < 4; ++i)
                    names.push_back(i <= l.stage ? destinations[i]
                                                 : std::string(i == 1   ? "小小帮手"
                                                               : i == 2 ? "见习管家"
                                                                        : "默契伙伴") +
                                                       "后解锁");
                house_ui::Menu(d, "今天去哪里", names, ctx.selected);
            }
            break;
        }
        case TripReport: {
            auto& l = ctx.state->life;
            Info(d, "小鲸的旅行报告",
                 {destinations[l.trip_id], l.gift ? gifts[l.gift - 1] : "礼物已经收下",
                  "A 收进收藏册", "再次旅行可能遇到新礼物"});
            break;
        }
        case MemoryGame:
        case ReactGame: {
            bool memory = ctx.view == MemoryGame;
            d.FillScreen(pale);
            Top(d, memory ? "记忆节奏" : "反应接鱼",
                std::to_string(memory ? ctx.game_length - 1 : ctx.play_round + 1) +
                    (memory ? "/3" : "/5"));
            int lit = memory ? (ctx.game_show && (ms - ctx.started) / 650 < ctx.game_length
                                    ? ctx.game_seq[(ms - ctx.started) / 650]
                                    : -1)
                             : ctx.play_target;
            Center(d,
                   memory ? ctx.game_show ? "记住亮起的顺序" : "按刚才顺序重现" : "按鱼下面的字母",
                   29, 16);
            for (int i = 0; i < 4; ++i) {
                Box(d, 4 + i * 39, 60, 35, 39, i == lit ? gold : cream, blue);
                if (!memory && i == lit)
                    Fish(d, 15 + i * 39, 67);
                Text(d, 15 + i * 39, memory ? 64 : 80, std::string(1, 'A' + i), 22);
            }
            if (!memory) {
                d.FillRect(5, 105, 150, 3, lav);
                d.FillRect(5, 105, std::max<int64_t>(0, 150 - (ms - ctx.started) * 150 / 2400), 3,
                           blue);
            }
            Foot(d, "ABCD游戏 长按B返回");
            break;
        }
        case GuessGame:
            List(d, "现在是 " + std::to_string(ctx.game_number) + "，猜下个",
                 {"更大", "更小", "一样大", "看看规则"});
            break;
        case BoardingConfirm:
            if (ctx.state->life.boarding)
                Info(d, "托管照料", {"当前正在托管", "接回后恢复成长", "A 接回小鲸"});
            else
                Info(d, "托管照料", {"暂停成长和出游", "回房按 A 接回", "A 确认托管"});
            break;
        case EndView:
            Info(d, "这一轮结束了",
                 {"小鲸选择离开小屋", "学习和衣服记录仍保留", "A 开始新的旅程", "B回到房间"});
            break;
        case RestartConfirm:
            Info(d, "开始新旅程？",
                 {"重置成长和关系", "保留鱼币、衣服和单词", "A 确认重新开始", "B取消"});
            break;
        case Action: {
            int t = ms - ctx.started, pose = std::max(0, Pose(ctx.action, t));
            room(pose, -1, ctx.action == 2);
            const char* labels[] = {"好吃！",     "喜欢摸摸头",   "做个好梦",
                                    "今天穿这套", "和你玩真开心", "泡泡澡真舒服"};
            Foot(d, labels[ctx.action]);
            if (ctx.action == 1 || ctx.action == 4) {
                Heart(d, 25, 60 - (t / 130) % 20);
                Heart(d, 124, 52 - (t / 180) % 18);
            }
            if (ctx.action == 0 && t < 650)
                Fish(d, 20 + std::min(32, t / 15), 83 - std::min(25, t / 20));
            if (ctx.action == 5)
                for (int i = 0; i < 7; ++i)
                    Circle(d, 32 + i * 15, 96 - (t / 40 + i * 9) % 65, 2 + i % 3, cream);
            break;
        }
        case Play:
            room(11);
            Box(d, 4, 30, 35, 39, cream, blue);
            Text(d, 12, 33, std::string(1, 'A' + ctx.play_target), 26);
            Foot(d, std::to_string(ctx.play_round + 1) + "/3 按同名字母");
            break;
        case Quiz:
        case Correct: {
            auto& w = ctx.words[ctx.word];
            bool reverse = s.pending_kind == 1;
            std::string prompt = reverse ? w.zh : w.en;
            d.FillScreen(cream);
            int size = Width(prompt, 20) <= 150 ? 20 : 16;
            if (Width(prompt, size) <= 150)
                Center(d, prompt, 3, size);
            else {
                auto rows = Wrap(prompt, 150, 14);
                for (size_t i = 0; i < std::min<size_t>(2, rows.size()); ++i)
                    Text(d, 5, 1 + i * 13, rows[i], 14);
            }
            for (int i = 0; i < 4; ++i) {
                int y = 29 + i * 20;
                d.FillRect(7, y, 146, 19, RGB(238, 241, 247));
                Text(d, 13, y + 1, std::string(1, 'A' + i), 13, blue);
                auto& option = ctx.words[ctx.options[i]];
                std::string label = reverse ? option.en : option.zh;
                int os = Width(label, 15) <= 113 ? 15 : 13;
                if (Width(label, os) <= 113)
                    Text(d, 37, y + 1, label, os, ink, 153);
                else {  // Long options alternate clipped segments; full words remain available.
                    auto rows = Wrap(label, 113, 12);
                    Text(d, 37, y + 2, rows[(ms / 2200) % rows.size()], 12, ink, 153);
                }
            }
            const auto& st = ctx.study;
            static constexpr const char* tag[] = {"新词", "复习", "错题", "加练"};
            auto progress = std::to_string(st.step) + "/4";
            d.FillRect(0, 110, 160, 18, pale);
            Text(d, 7, 112, std::string(tag[int(st.kind)]) + "  " + progress, 13, ink);
            Text(d, 153 - Width("长按B返回", 12), 113, "长按B返回", 12, blue);
            if (ctx.view == Correct) {
                d.FillRect(0, 28, 160, 82, cream);
                Box(d, 7, 29, 146, 78, RGB(228, 241, 238), lav);
                auto line = st.just_passed ? "这个词过关啦" : st.passed ? "已过关" : "掌握 " + progress;
                Center(d, line, 36, 16, ink);
                Center(d, st.kind == pocket_game::StudyKind::Practice ? "加练不改变进度"
                        : st.next_days ? std::to_string(st.next_days) + " 天后复习"
                                       : "联网校时后安排", 61, 14, blue);
                Center(d, ctx.message, 83, 14, pink);
            }
            break;
        }
        case Explain: {
            auto& e = ctx.explanations[ctx.ex_page];
            d.FillScreen(cream);
            Top(d, ctx.ex_page == 0 ? "答错啦 稍后再试" : e.title,
                std::to_string(ctx.ex_page + 1) + "/" + std::to_string(ctx.explanations.size()));
            if (!e.word.empty()) {
                if (Width(e.word, 18) > 148) {
                    auto rows = Wrap(e.word, 148, 18);
                    for (size_t i = 0; i < std::min<size_t>(2, rows.size()); i++)
                        Text(d, 6, 25 + i * 21, rows[i], 18);
                } else
                    Text(d, 6, 32, e.word, Width(e.word, 24) <= 148 ? 24 : 18);
                Text(d, 6, 75, e.meaning, Width(e.meaning, 22) <= 148 ? 22 : 18);
            } else
                for (size_t i = 0; i < e.lines.size(); i++)
                    Text(d, 6, 30 + i * 25, e.lines[i], 16);
            Foot(d, "A下一题 B返回 C/D解释");
            break;
        }
        case Result: {
            d.FillScreen(cream);
            Top(d, ctx.practice ? "加练结束" : "本次学完啦");
            const auto& st = ctx.study;
            Center(d, "已过关 " + std::to_string(st.passed_count) + "/" +
                       std::to_string(ctx.study_total), 34, 16);
            Center(d, ctx.round ? "本次答对 " + std::to_string(ctx.correct) + "/" +
                       std::to_string(ctx.round) : "暂时没有到期词", 61, 14, blue);
            Center(d, st.remaining_retry ? std::to_string(st.remaining_retry) + " 个错词稍后再试"
                      : Now() < pet_game::kValidTime ? "联网校时后排复习" : "到期再来复习吧", 86, 14, pink);
            Foot(d, "A 自选加练    B 返回");
            break;
        }
        case Mistakes: {
            std::vector<std::string> rows;
            for (auto i : ctx.wrong)
                rows.push_back(ctx.words[i].en);
            if (rows.empty())
                rows = {"这一轮全答对了！", "休息一下也很好。"};
            Info(d, "本轮错词", rows, ctx.ex_page);
            break;
        }
        case Wardrobe:
        case Buy:
        case OutfitInfo: {
            int item = ctx.wardrobe;
            house_ui::Room(d, item < 3 ? item : s.outfit, Idle(ms));
            if (item >= 3 && item < 6)
                house_ui::Accessory(d, item - 2, 83, 50);
            if (item >= 6 && item < 9)
                house_ui::Decor(d, 1u << (item - 6));
            Top(d, pet_shop::names[item], std::to_string(item + 1) + "/12");
            Text(d, 5, 33, "鱼币" + std::to_string(s.coins), 12, blue);
            if (item >= 9) {
                Box(d, 104, 58, 43, 38, cream, lav);
                Fish(d, 118, 71);
                Text(d, 104, 99, "小点心", 12);
            }
            if (ctx.view == Buy) {
                Box(d, 4, 61, 152, 51, cream, lav);
                Center(d, "需要 " + std::to_string(pet_shop::prices[item]) + " 鱼币", 68, 16);
                Center(d, "现有 " + std::to_string(s.coins), 90, 14);
                Foot(d, "A确认兑换 B取消");
            } else
                Foot(d,
                     pet_shop::Owned(*ctx.state, item)
                         ? (item < 3 ? "A穿上 B返回" : "A装扮/收起 B返回")
                         : "A兑换" + std::to_string(pet_shop::prices[item]) + " B返回",
                     true);
            break;
        }
        case LunchGame: {
            auto& g = ctx.lunch;
            d.FillScreen(cream);
            Top(d, "鱼粮便当", std::to_string(g.count) + "/2");
            Text(d, 7, 32, std::string("想吃") + pet_activities::tastes[g.preference], 14);
            Text(d, 7, 53, "预算 " + std::to_string(5 - g.spent), 12, blue);
            SpriteScaled(d, s.outfit, g.count ? 5 : 0, 111, 29, 42, 50);
            for (int i = 0; i < 3; ++i) {
                int x = 5 + i * 51;
                Box(d, x, 75, 48, 34, i == g.selection ? lav : pale, cream);
                Text(d, x + 3, 77,
                     std::to_string(pet_activities::food[g.items[i]].cost) +
                         (g.chosen & (1 << i) ? " 已装" : " 点"),
                     12);
                Text(d, x + 3, 94, pet_activities::food[g.items[i]].name, 12, ink, x + 47);
            }
            Foot(d, "C‹ A装盒 B返回 ›D");
            break;
        }
        case TideGame: {
            auto& g = ctx.tide;
            int64_t t = ms - ctx.started;
            int phase = g.Phase(t), safe = g.SafeLane(t);
            d.FillScreen(pale);
            Top(d, "潮汐送信", std::to_string(g.steps) + "/6");
            Center(d,
                   phase >= 6   ? "浪来啦！走亮路"
                   : phase >= 4 ? "浪要来，找亮路"
                                : "退潮了，可以走",
                   30, 12, blue);
            for (int i = 0; i < 3; ++i) {
                int x = 14 + i * 47;
                Box(d, x, 49, 38, 60, i == safe ? cream : RGB(214, 226, 235), lav);
                for (int y = 55; y < 105; y += 14)
                    d.FillRect(x + 4, y, 30, 1, lav);
                if (phase >= 6 && i != safe)
                    for (int y = 60; y < 100; y += 14)
                        d.FillRect(x + 1, y, 36, 6, RGB(154, 190, 209));
            }
            int y = 79 - g.steps * 5;
            SpriteScaled(d, s.outfit, 0, 18 + g.lane * 47, y, 28, 33);
            if (t < g.next)
                Text(d, 8, 96, g.wet ? "信封甩甩水" : "小跑中", 12, blue);
            Foot(d, "C‹ A前进 B返回 ›D");
            break;
        }
        case SettingsView:
            List(d, "设备设置", {"音量", "亮度", "网络", "设备信息"});
            break;
        case Message:
            Info(d, "小提示", {ctx.message}, ctx.ex_page);
            break;
    }
    if (!ctx.storage || ctx.save_fault) {
        // Reserve the outer four pixels for a fault marker; never cover a title or option.
        d.FillRect(156, 0, 4, 7, gold);
        d.FillRect(157, 1, 2, 3, ink);
        d.FillRect(157, 5, 2, 1, ink);
    } else if (ctx.saved != s.revision && ctx.view == Home)
        d.FillRect(104, 5, 4, 4, gold);
}
std::string SaveDescription() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (!ctx.state || !ctx.storage)
        return "存储未就绪";
    if (ctx.save_fault)
        return "保存失败 E" + std::to_string(ctx.last_save_errno.load());
    return ctx.saved == ctx.state->old.revision ? "存档已保存" : "正在保存";
}
std::string Status() {
    // Filesystem queries can wait behind GC; do not hold the UI state mutex.
    size_t total = 0, used = 0;
    bool have_usage = esp_spiffs_info("storage", &total, &used) == ESP_OK;
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (!ctx.state)
        return "{\"ready\":false}";
    auto& s = ctx.state->old;
    auto j = cJSON_CreateObject();
    cJSON_AddBoolToObject(j, "ready", true);
    cJSON_AddNumberToObject(j, "version", 3);
    cJSON_AddStringToObject(j, "firmware_revision", "5.4.1-little-days");
    cJSON_AddNumberToObject(j, "words", ctx.words.size());
    cJSON_AddNumberToObject(j, "food", s.coins);
    cJSON_AddNumberToObject(j, "coins", s.coins);
    cJSON_AddNumberToObject(j, "principal", s.principal);
    cJSON_AddNumberToObject(j, "correct", s.correct);
    cJSON_AddNumberToObject(j, "reviewed", s.reviewed);
    cJSON_AddNumberToObject(j, "memory_count", s.memory_count);
    cJSON_AddNumberToObject(j, "revision", s.revision);
    cJSON_AddNumberToObject(j, "saved_revision", ctx.saved);
    cJSON_AddNumberToObject(j, "save_errors", ctx.errors);
    cJSON_AddBoolToObject(j, "save_fault", ctx.save_fault);
    cJSON_AddNumberToObject(j, "last_save_errno", ctx.last_save_errno);
    cJSON_AddNumberToObject(j, "last_save_stage", ctx.last_save_stage);
    cJSON_AddNumberToObject(j, "last_gc_result", ctx.last_gc_result);
    cJSON_AddBoolToObject(j, "storage_ready", ctx.storage);
    if (have_usage) {
        cJSON_AddNumberToObject(j, "storage_total", total);
        cJSON_AddNumberToObject(j, "storage_used", used);
    }
    cJSON_AddNumberToObject(j, "view", ctx.view);
    cJSON_AddNumberToObject(j, "feature", ctx.feature);
    cJSON_AddNumberToObject(j, "menu_selection", ctx.selected);
    cJSON_AddNumberToObject(j, "level", ctx.state->progress.level);
    cJSON_AddNumberToObject(j, "growth_xp", pet_progress::Xp(*ctx.state));
    cJSON_AddNumberToObject(j, "chapter_words", ctx.state->progress.chapter_count);
    cJSON_AddNumberToObject(j, "chapter_passed", ChapterPassed());
    auto groups = cJSON_AddArrayToObject(j, "vocab_groups");
    for (auto& stats : VocabStats()) {
        auto row = cJSON_CreateObject();
        cJSON_AddNumberToObject(row, "total", stats.total);
        cJSON_AddNumberToObject(row, "seen", stats.seen);
        cJSON_AddNumberToObject(row, "passed", stats.passed);
        cJSON_AddItemToArray(groups, row);
    }
    cJSON_AddNumberToObject(j, "study_group", ctx.study_group);
    cJSON_AddNumberToObject(j, "book_group", ctx.book_group);
    cJSON_AddNumberToObject(j, "word_medal", ctx.badge);
    cJSON_AddNumberToObject(j, "word_medals_collected", pet_life::CountBits(ctx.state->life.achievements >> 8));
    cJSON_AddNumberToObject(j, "study_total", ctx.study_total);
    cJSON_AddNumberToObject(j, "sound_pending", ctx.sound_count);
    cJSON_AddNumberToObject(j, "sound_dropped", ctx.sound_dropped);
    cJSON_AddBoolToObject(j, "ui_paused", ctx.paused);
    cJSON_AddNumberToObject(j, "outfit", s.outfit);
    cJSON_AddNumberToObject(j, "outfit_owned", s.outfit_owned);
    cJSON_AddNumberToObject(j, "hunger", s.hunger);
    cJSON_AddNumberToObject(j, "affection", ctx.state->affection);
    cJSON_AddNumberToObject(j, "pending_word", s.pending_word);
    cJSON_AddNumberToObject(j, "state_bytes", sizeof(State));
    cJSON_AddNumberToObject(j, "encoded_state_bytes", EncodedSize(*ctx.state));
    const auto& life_state = ctx.state->life;
    auto life = cJSON_AddObjectToObject(j, "life");
    cJSON_AddNumberToObject(life, "stage", life_state.stage);
    cJSON_AddNumberToObject(life, "age_minutes", life_state.age_minutes);
    cJSON_AddNumberToObject(life, "xp", life_state.xp);
    cJSON_AddNumberToObject(life, "cared_days", life_state.cared_days);
    cJSON_AddNumberToObject(life, "joy", life_state.joy);
    cJSON_AddNumberToObject(life, "energy", life_state.energy);
    cJSON_AddNumberToObject(life, "clean", life_state.clean);
    cJSON_AddNumberToObject(life, "trust", life_state.trust);
    cJSON_AddNumberToObject(life, "relation", pet_life::Relation(life_state));
    cJSON_AddNumberToObject(life, "neglect_minutes", life_state.neglect_minutes);
    cJSON_AddBoolToObject(life, "sleeping", life_state.sleeping);
    cJSON_AddBoolToObject(life, "boarding", life_state.boarding);
    cJSON_AddBoolToObject(life, "ended", life_state.ended);
    cJSON_AddBoolToObject(life, "illness", life_state.illness);
    cJSON_AddNumberToObject(life, "trip_end", life_state.trip_end);
    cJSON_AddNumberToObject(life, "collection", life_state.collection);
    cJSON_AddNumberToObject(life, "achievements", life_state.achievements);
    cJSON_AddNumberToObject(life, "generations", life_state.generations);
    cJSON_AddBoolToObject(j, "clock_valid", Now() != 0);
    if (ctx.view == Quiz || ctx.view == Correct || ctx.view == Explain || ctx.view == Result) {
        constexpr const char* kinds[] = {"new", "review", "retry", "practice"};
        cJSON_AddStringToObject(j, "study_kind",
                                ctx.view == Result ? "done" : kinds[int(ctx.study.kind)]);
        cJSON_AddNumberToObject(j, "study_step", ctx.study.step);
        cJSON_AddNumberToObject(j, "study_new", ctx.study.remaining_new);
        cJSON_AddNumberToObject(j, "study_due", ctx.study.remaining_due);
        cJSON_AddNumberToObject(j, "study_retry", ctx.study.remaining_retry);
        cJSON_AddBoolToObject(j, "study_passed", ctx.study.passed);
        cJSON_AddNumberToObject(j, "study_passed_count", ctx.study.passed_count);
        cJSON_AddNumberToObject(j, "study_next_days", ctx.study.next_days);
    }
    if (ctx.word >= 0) {
        cJSON_AddStringToObject(j, "question", ctx.words[ctx.word].en.c_str());
        cJSON_AddNumberToObject(j, "question_kind", s.pending_kind);
        cJSON_AddNumberToObject(j, "answer_index", ctx.answer);
    }
    auto p = cJSON_PrintUnformatted(j);
    std::string result = p ? p : "{}";
    cJSON_free(p);
    cJSON_Delete(j);
    return result;
}
std::string ExportWords() {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    std::string result;
    const size_t size = vocab_bank::Serialize(ctx.words);
#ifdef ESP_PLATFORM
    if (heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) < size + 1024)
        return {};
#endif
    result.reserve(size);
    vocab_bank::Serialize(ctx.words, &result);
    return result;
}
std::string ImportWords(const std::string& json) {
    std::lock_guard<std::recursive_mutex> l(ctx.mutex);
    if (!ctx.storage || !ctx.state)
        return "{\"ok\":false,\"error\":\"存储不可用\"}";
    if (ctx.state->old.pending)
        return "{\"ok\":false,\"error\":\"请先完成当前题目\"}";
#ifdef ESP_PLATFORM
    constexpr uint32_t ram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    constexpr size_t bank = sizeof(Word) * pet_game::kWordCapacity;
    if (heap_caps_get_largest_free_block(ram) < bank + 4096 ||
        heap_caps_get_free_size(ram) < bank + json.size() + 96 * 1024)
        return R"({"ok":false,"error":"设备内存不足，请停止播放后再试"})";
#endif
    std::vector<Word> words;
    if (!ParseWords(json, words))
        return R"({"ok":false,"error":"词包需 6 至 3000 个不重复的词，至少四种释义，最大 256 KiB"})";
    vocab_bank::Extend(words, false);
    const auto ids = vocab_bank::SortedIds(words);
    const auto& state = *ctx.state;
    for (uint32_t i = 0; i < state.progress.chapter_count; ++i)
        if (vocab_bank::Find(words, ids, state.progress.chapter[i]) < 0)
            return R"({"ok":false,"error":"请保留本章必学单词，可以追加新词"})";
    size_t required = state.old.memory_count + words.size();
    for (int k = 0; k < state.old.memory_count; ++k) {
        auto& m = state.old.memories[k];
        if (!m.direction && vocab_bank::Find(words, ids, m.id) >= 0)
            --required;
    }
    if (required > pet_game::kWordCapacity)
        return R"({"ok":false,"error":"已有学习记录和新增词合计超过 3000，请保留已学词并减少新词"})";
    if (vocab_bank::Serialize(words) > vocab_bank::kUploadLimit)
        return R"({"ok":false,"error":"展开后词包超过 256 KiB，请减少自定义例句"})";
    FILE* f = fopen("/data/pet-words.tmp", "wb");
    bool ok = f && fwrite(json.data(), 1, json.size(), f) == json.size();
    if (f) {
        if (fflush(f))
            ok = false;
        if (fclose(f))
            ok = false;
    }
    if (ok) {
        remove("/data/pet-words.old");
        rename("/data/pet-words.json", "/data/pet-words.old");
        ok = rename("/data/pet-words.tmp", "/data/pet-words.json") == 0;
    }
    if (!ok)
        return "{\"ok\":false,\"error\":\"保存失败，旧词包仍保留\"}";
    ctx.words.swap(words);
    IndexWords(true);
    ctx.study_group = 0;
    ctx.study_total = int(ctx.words.size());
    ctx.study = {};
    ctx.word = -1;
    ctx.wrong.clear();
    ctx.feature = 0;
    Enter(Home);
    return "{\"ok\":true}";
}
}  // namespace desktop_pet
