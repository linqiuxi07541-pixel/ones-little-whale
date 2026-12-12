// Host-only. Check the actual firmware scheduler, persistence, import and key handlers.
#include <chrono>
#include <ctime>
#include <set>
#include <unordered_map>
#include <utility>
namespace desktop_pet {
static std::time_t wall = 1796563608;
static std::time_t time(std::time_t*) { return wall; }
}
#include "host54.inc"
#include "pet_words.h"
#include "pocket_words.h"
#include "pocket_extra53.h"

namespace {
using namespace desktop_pet;
using pocket_game::StudyKind;
using Clock = std::chrono::steady_clock;
const uint8_t buttons[] = {4, 8, 2, 1};
constexpr uint32_t day = 86400;
constexpr int limit = pet_game::kWordCapacity;
static_assert(limit == 3000, "Revisit migration tests when capacity changes");

double milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
void restart() {
    ctx.state->~State();
    heap_caps_free(ctx.state);
    ctx.~Context();
    new (&ctx) Context();
    host_time = 1000000;
    Init();
    assert(ctx.state && ctx.view == Home && Now() == wall);
}
void persist_and_restart() {
    const auto rev = ctx.state->old.revision;
    assert(PersistSlot("/data/pet3-a.bin", *ctx.state));
    restart();
    assert(ctx.saved == rev);
}
uint32_t question() {
    assert(ctx.view == Quiz && ctx.state->old.pending && ctx.word >= 0);
    const auto& w = ctx.words.at(ctx.word);
    assert(w.id == ctx.state->old.pending_word && ctx.options[ctx.answer] == ctx.word);
    assert(!ctx.study_group || (w.mask & (1 << (ctx.study_group - 1))));
    std::set<std::string> zh, en;
    for (int idx : ctx.options) {
        assert(zh.insert(std::string(ctx.words.at(idx).zh)).second);
        assert(en.insert(std::string(ctx.words.at(idx).en)).second);
    }
    return w.id;
}
void right() {
    Key(buttons[ctx.answer]);
    assert(ctx.view == Correct && !ctx.state->old.pending);
    host_time += 2000000;
    Tick();
    assert(ctx.view == Quiz || ctx.view == Result);
}
void seed(uint32_t id, uint32_t now, int kind = 0) {
    auto& s = *ctx.state;
    s.old.pending = 1;
    s.old.pending_word = id;
    s.old.pending_kind = kind;
    assert(pocket_game::Answer(s, id, true, now));
}
void check_stats(bool report = false) {
    auto stats = VocabStats();
    std::unordered_map<uint32_t, int> slots;
    auto& s = *ctx.state;
    for (int i = 0; i < s.old.memory_count; ++i)
        if (!s.old.memories[i].direction)
            assert(slots.emplace(s.old.memories[i].id, i).second);
    int total[5]{}, seen[5]{}, passed[5]{};
    std::set<uint32_t> ids;
    std::set<std::string> names;
    for (auto& w : ctx.words) {
        auto name = std::string(w.en);
        auto meaning = std::string(w.zh);
        assert(!name.empty() && !meaning.empty() && w.mask && !(w.mask & ~15));
        assert(w.id == pet_game::Hash((name + "|" + meaning).c_str()));
        assert(ids.insert(w.id).second && names.insert(name).second);
        auto i = slots.find(w.id);
        for (int g = 0; g <= 4; ++g) {
            if (g && !(w.mask & (1 << (g - 1))))
                continue;
            ++total[g];
            if (i != slots.end() && !pocket_game::Fresh(s.old.memories[i->second])) {
                ++seen[g];
                passed[g] += s.progress.passed[i->second];
            }
        }
    }
    for (int g = 0; g <= 4; ++g) {
        auto& a = stats[g];
        assert(a.total == total[g] && a.seen == seen[g] && a.passed == passed[g]);
        const int pct = total[g] ? passed[g] * 100 / total[g] : 0;
        std::string expected = !total[g] ? "--" : !pct && passed[g] ? "<1%" : std::to_string(pct) + "%";
        assert(BookPercent(a.passed, a.total) == expected);
        if (report)
            printf("  group=%d total=%d seen=%d passed=%d (%s)\n", g, total[g], seen[g],
                   passed[g], expected.c_str());
    }
}

void legacy() {
    std::vector<uint32_t> original;
    std::set<std::string> names;
    auto append = [&](auto& items) {
        for (auto& w : items)
            if (names.insert(w.en).second)
                original.push_back(pet_game::Hash((std::string(w.en) + "|" + w.zh).c_str()));
    };
    append(pet_words::items);
    append(pocket_words::items);
    assert(original.size() == 137);
    append(pocket_extra53::items);
    assert(original.size() == 233);
    auto& s = *ctx.state;
    s.progress.chapter_count = 137;
    std::copy_n(original.begin(), 137, s.progress.chapter);
    for (auto id : original) {
        assert(Find(id) >= 0);
        seed(id, wall - 11 * day, 0);
        seed(id, wall - 10 * day, 1);
        seed(id, wall - 7 * day, 0);
        seed(id, wall, 1);
    }
    assert(pet_progress::Passed(s) == 137);
    auto saved = std::make_unique<State>(s);
    persist_and_restart();
    assert(!memcmp(saved.get(), ctx.state, sizeof(State)));
    assert(ctx.words.size() >= 2000 && VocabStats()[0].passed == 233);
    check_stats(true);
    StartRound(0);
    assert(ctx.study.remaining_new == int(ctx.words.size()) - 233);
    assert(ctx.study.kind == StudyKind::New && !ctx.study.remaining_due);
    puts("PASS: 233 original IDs, mastery, 137 required IDs, deadlines and earnings all survived restart");
}

void groups() {
    assert(BookPercent(0, 0) == "--" && BookPercent(0, 233) == "0%");
    assert(BookPercent(1, 3000) == "<1%" && BookPercent(30, 3000) == "1%");
    assert(BookPercent(2, 3) == "66%" && BookPercent(2999, 3000) == "99%");
    assert(BookPercent(3000, 3000) == "100%");
    check_stats();
    Key(8);
    assert(ctx.view == Cover);
    const auto initial_rev = ctx.state->old.revision;
    Key(4);
    assert(ctx.view == Quiz && ctx.study_group == 0);
    Key(16);
    assert(ctx.view == Cover);
    assert(ctx.state->old.revision == initial_rev);
    Key(4);
    question();
    Key(buttons[ctx.answer]);
    const auto answered_rev = ctx.state->old.revision;
    assert(ctx.view == Correct && answered_rev > initial_rev);
    NextQuestion();  // isolate dispatch from independent pet time ticks
    assert(ctx.view == Quiz);
    Key(16);
    assert(ctx.view == Cover && ctx.state->old.revision == answered_rev);
    puts("PASS: entering, auto-selecting and leaving a prompt do not request extra flash writes");
    Key(2);
    Key(4);
    assert(ctx.view == GrowthMenu);
    Key(4);
    assert(ctx.view == WordBook && ctx.book_group == 0);
    for (int g = 0; g <= 4; ++g) {
        assert(ctx.view == WordBook && ctx.book_group == g);
        auto stats = VocabStats();
        assert(stats[g].total > 0);
        Key(4);
        assert(ctx.view == Quiz && ctx.study_group == g && ctx.study_total == stats[g].total);
        for (int i = 0; i < 5; ++i) {
            question();
            for (int idx : ctx.options)
                assert(g == 0 || (ctx.words[idx].mask & (1 << (g - 1))));
            right();
        }
        Key(16);
        assert(ctx.view == WordBook && ctx.book_group == g);
        check_stats();
        Key(1);
    }
    assert(ctx.book_group == 0);
    Key(2);
    assert(ctx.book_group == 4);
    Key(8);
    assert(ctx.view == GrowthMenu);
    Key(1);
    Key(4);
    assert(ctx.view == WordBadges);
    assert(ctx.badge == 0 && Medal(0).earned && !Medal(0).collected);
    const auto before = ctx.state->old.coins;
    Key(2);
    assert(ctx.badge == 23 && !Medal(23).earned);
    Key(4);
    assert(!Medal(23).collected && ctx.state->old.coins == before);
    Key(1);
    assert(ctx.badge == 0);
    Key(8);
    assert(ctx.view == GrowthMenu);
    check_stats(true);
    puts("PASS: book, badges, five filters, both navigation directions, lesson return and percentage boundaries");
}

std::string make_pack(int count, bool duplicate = false, bool replace_last = false) {
    std::string json = "{\"words\":[";
    for (int i = 0; i < count; ++i) {
        int key = i;
        if (duplicate && i == count - 1)
            key = 0;
        if (replace_last && i == count - 1)
            key = count + 7;
        std::string en, zh;
        if (key < int(ctx.words.size())) {
            en = std::string(ctx.words[key].en);
            zh = std::string(ctx.words[key].zh);
        } else {
            en = "zzz ";
            for (int n : {676, 26, 1})
                en.push_back('a' + key / n % 26);
            zh = "补充";
        }
        assert(en.find_first_of("\"\\") == std::string::npos && zh.find_first_of("\"\\") == std::string::npos);
        if (i)
            json += ",";
        json += "{\"en\":\"" + en + "\",\"zh\":\"" + zh + "\"}";
    }
    return json + "]}";
}
bool import_ok(const std::string& json) {
    auto result = ImportWords(json);
    auto* root = cJSON_Parse(result.c_str());
    assert(root);
    bool ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"));
    cJSON_Delete(root);
    if (!ok)
        printf("  import rejected: %s\n", result.c_str());
    return ok;
}
void roundtrip() {
    auto before = ExportWords();
    assert(before.size() <= 256 * 1024 && !before.empty());
    const auto n = ctx.words.size();
    assert(import_ok(before));
    assert(ctx.words.size() == n && ExportWords() == before);
    assert(!import_ok(make_pack(3001)) && !import_ok(make_pack(3000, true)));
    assert(!import_ok(std::string(256 * 1024 + 1, ' ') + before));
    assert(ctx.words.size() == n && ExportWords() == before);
    persist_and_restart();
    assert(ExportWords() == before);
    check_stats();
    // Import new text from a temporary JSON buffer. Its strings must outlive
    // both the parser's row objects and the original caller's buffer.
    auto edited = make_pack(int(n));
    edited.insert(edited.find('}'), R"(,"ex":"A \"quote\"\nline","eg":"It's a test.","tr":"例句")");
    assert(import_ok(edited));
    edited.clear();
    edited.shrink_to_fit();
    assert(std::string(ctx.words[0].ex) == "A \"quote\"\nline");
    const auto changed = ExportWords();
    assert(import_ok(changed));
    persist_and_restart();
    assert(std::string(ctx.words[0].ex) == "A \"quote\"\nline");
    assert(std::string(ctx.words[0].eg) == "It's a test." && std::string(ctx.words[0].tr) == "例句");
    printf("PASS: %zu-byte export/import/reboot; oversized JSON, 3001 words and duplicate names rejected\n", before.size());
}

void complete() {
    const int n = int(ctx.words.size());
    assert(n >= 2000 && n <= limit);
    for (int step = 1; step <= 4; ++step) {
        auto start_time = Clock::now();
        StartRound(0);
        std::set<uint32_t> asked;
        for (int i = 0; i < n; ++i) {
            assert(asked.insert(question()).second);
            assert(ctx.study.kind == (step == 1 ? StudyKind::New : StudyKind::Review));
            assert(ctx.study.step == step - 1);
            right();
        }
        assert(ctx.view == Result && !ctx.state->old.pending && !ctx.study.remaining_due &&
               !ctx.study.remaining_new && !ctx.study.remaining_retry);
        assert(ctx.study.passed_count == (step == 4 ? n : 0));
        double elapsed = milliseconds(start_time);
        check_stats(step == 4);
        auto saved = Clock::now();
        assert(PersistSlot("/data/pet3-a.bin", *ctx.state));
        auto save_ms = milliseconds(saved);
        printf("  step=%d words=%d host_answer+select=%.3fms/question save+verify=%.3fms bytes=%zu\n",
               step, n, elapsed / n, save_ms, EncodedSize(*ctx.state));
        restart();
        wall += pocket_game::kIntervals[step] * day - 1;
        StartRound(0);
        assert(ctx.view == Result);
        ++wall;
    }
    assert(pet_progress::Passed(*ctx.state) == ctx.state->progress.chapter_count);
    assert(VocabStats()[0].passed == n);
    puts("PASS: all IDs tested once per due date with four-step mastery and read-back across restarts");
    static_assert(kMedalCount == 24);
    Enter(WordBadges);
    ctx.state->life.achievements |= 0x81u;  // pre-existing care badges, distinct from word badges
    auto coins = ctx.state->old.coins;
    const auto low = ctx.state->life.achievements & 255u;
    for (int i = 0; i < kMedalCount; ++i) {
        ctx.badge = i;
        auto m = Medal(i);
        assert(m.earned && !m.collected && m.reward > 0);
        Key(4);
        coins += m.reward;
        assert(Medal(i).collected && ctx.state->old.coins == coins);
        ctx.badge = i;
        Key(4);
        assert(ctx.state->old.coins == coins);
    }
    assert(ctx.state->life.achievements == (0xffffff00u | low));
    persist_and_restart();
    auto generation = ctx.state->life.generations;
    ctx.state->life.ended = 1;
    Key(4);
    assert(ctx.view == EndView);
    Key(4);
    assert(ctx.view == RestartConfirm);
    Key(4);
    assert(ctx.view == Home && ctx.state->life.generations == generation + 1);
    persist_and_restart();
    Enter(WordBadges);
    for (int i = 0; i < kMedalCount; ++i) {
        assert(Medal(i).collected);
        ctx.badge = i;
        Key(4);
        assert(ctx.state->old.coins == coins);
    }
    puts("PASS: every medal pays once, including bit 31; restart and next generation cannot reclaim any reward");
}

void capacity() {
    assert(import_ok(make_pack(limit)));
    assert(ctx.words.size() == limit);
    for (int i = 0; i < limit; ++i)
        seed(ctx.words[i].id, wall - day);
    assert(ctx.state->old.memory_count == limit);
    assert(!pet_game::Memory(ctx.state->old, 0xffffffffu, 0, true));
    assert(!import_ok(make_pack(limit, false, true)));
    persist_and_restart();
    assert(ctx.state->old.memory_count == limit && ctx.words.size() == limit);
    check_stats();
    StartRound(0);
    assert(ctx.study.remaining_due == limit);
    std::set<uint32_t> unique;
    auto start_time = Clock::now();
    for (int i = 0; i < limit; ++i) {
        assert(unique.insert(question()).second);
        right();
    }
    assert(ctx.view == Result);
    auto ms = milliseconds(start_time);
    auto& s = *ctx.state;
    reject_large_writes = true;
    auto save_time = Clock::now();
    assert(PersistSlot("/data/pet3-a.bin", s));
    auto save_ms = milliseconds(save_time);
    auto bytes = EncodedSize(s);
    assert(bytes == std::filesystem::file_size("test-data/pet3-a.bin"));
    ++s.old.revision;
    test_gc_failures = 4;
    assert(!PersistSlot("/data/pet3-b.bin", s) && ctx.save_fault);
    auto good = std::make_unique<State>();
    assert(ReadV3("/data/pet3-a.bin", *good) && good->old.memory_count == limit);
    assert(PersistSlot("/data/pet3-b.bin", s) && !ctx.save_fault);
    restart();
    check_stats();
    assert(ctx.state->old.memory_count == limit && VocabStats()[0].seen == limit);
    printf("PASS: 3000 unique due questions, full history preserved on rejected replacement and GC failure. "
           "Host %.3fms/question, %.3fms save+verify, %zu encoded bytes/slot; sizeof(State)=%zu\n",
           ms / limit, save_ms, bytes, sizeof(State));
}
}  // namespace

int main(int argc, char** argv) {
    setbuf(stdout, nullptr);
    assert(argc >= 2 && std::filesystem::exists("isolated-replay"));
    const std::string name = argv[1];
    assert(std::filesystem::create_directory("test-data"));
    desktop_pet::Init();
    assert(desktop_pet::ctx.state && desktop_pet::Now() == desktop_pet::wall);
    if (name == "legacy") legacy();
    else if (name == "groups") groups();
    else if (name == "roundtrip") roundtrip();
    else if (name == "complete") complete();
    else if (name == "capacity") capacity();
    else return 2;
    return 0;
}
