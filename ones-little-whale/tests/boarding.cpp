// Isolated, synthetic boarding regression. Compile with run.py.
#include <ctime>
namespace desktop_pet {
static std::time_t wall = 1796563608;
static std::time_t time(std::time_t*) { return wall; }
}
#include "host54.inc"

namespace {
using namespace desktop_pet;
constexpr uint8_t A = 4, B = 8, C = 2, D = 1;
constexpr int day = 86400;
constexpr const char* first = "/data/pet3-a.bin";
constexpr const char* second = "/data/pet3-b.bin";

void restart() {
    ctx.state->~State();
    heap_caps_free(ctx.state);
    ctx.~Context();
    new (&ctx) Context();
    host_time = 1000000;
    Init();
    assert(ctx.state && ctx.view == Home && !ctx.save_fault);
}

void elapsed(int seconds) {
    host_time += 1000000LL * seconds;
    if (wall) wall += seconds;
    Tick();
}

void same_game(const State& original) {
    // All fields except the boarding flag, revision and clock anchor must survive.
    auto clone = std::make_unique<State>(*ctx.state);
    clone->old.revision = original.old.revision;
    clone->life.boarding = original.life.boarding;
    clone->life.last_utc = original.life.last_utc;
    clone->life.unsynced_seconds = original.life.unsynced_seconds;
    assert(!std::memcmp(clone.get(), &original, sizeof(State)));
}

void physical_short_a() {
    PocketKeys keys;
    auto t = Ms();
    assert(!keys.Update(A, t, Revision(), true, BOccupied()));
    assert(!keys.Update(A, t + 45, Revision(), true, BOccupied()));
    const auto event = keys.Update(0, t + 90, Revision(), true, BOccupied());
    assert(event == A);
    Key(event);
    assert(!keys.Update(0, t + 120, Revision(), true, BOccupied()));
}
}  // namespace

int main() {
    using namespace desktop_pet;
    setbuf(stdout, nullptr);
    assert(std::filesystem::is_empty("test-data"));
    Init();
    assert(ctx.state && ctx.view == Home && !ctx.state->life.boarding);
    radio::Display display;
    auto& s = *ctx.state;
    s.old.coins = 152;
    s.old.hunger = 60;
    s.old.outfit_owned = 7;
    s.old.outfit = 0;
    s.life.age_minutes = 414;
    s.life.achievements = (1u << 28) | 0x101u;
    s.progress.level = 12;
    s.old.correct = 1;
    s.old.memory_count = 1;
    auto& memory = s.old.memories[0];
    memory.id = ctx.words[0].id;
    memory.stage = memory.successes = memory.interval = 1;
    memory.due = wall + day;
    s.seen[0] = 1;
    pet_game::Changed(s.old);
    assert(pocket_game::Valid(s));
    const auto base = std::make_unique<State>(s);
    const auto rev = s.old.revision;
    Key(A); assert(ctx.view == Interact);
    Key(B); assert(ctx.view == Home);
    Key(B); assert(ctx.view == Cover);
    Key(C); assert(ctx.feature == 4);
    Key(A); assert(ctx.view == GrowthMenu);
    Key(C); assert(ctx.selected == 7);
    Key(A); assert(ctx.view == BoardingConfirm);
    Key(B); assert(ctx.view == GrowthMenu && !s.life.boarding && s.old.revision == rev);
    OpenBoarding(); Key(A);
    assert(ctx.view == Home && s.life.boarding && s.old.revision == rev + 1);
    same_game(*base);
    snap(display, "boarding");
    const auto boarded = pixels;
    Key(B); assert(ctx.view == Cover && s.life.boarding);
    Key(B); assert(ctx.view == Home && s.life.boarding);
    Key(C); Key(D);
    assert(ctx.view == Home && s.life.boarding && s.old.revision == rev + 1);
    assert(PersistSlot(first, s));
    puts("PASS  menu confirmation, B cancel, B feature list, C/D do not dismiss boarding");

    wall += 6 * day;
    restart();
    assert(ctx.state->life.boarding && ctx.saved == rev + 1);
    auto ui = Revision();
    physical_short_a();
    assert(ctx.view == Home && !ctx.state->life.boarding && Revision() != ui);
    assert(ctx.state->old.revision == rev + 2 && ctx.saved != ctx.state->old.revision);
    same_game(*base);
    snap(display, "home");
    assert(!std::equal(pixels.begin() + 114 * 160, pixels.end(), boarded.begin() + 114 * 160));
    assert(PersistSlot(second, *ctx.state));
    restart();
    assert(!ctx.state->life.boarding && ctx.saved == rev + 2 && !ctx.save_fault);
    same_game(*base);
    elapsed(60);
    assert(ctx.state->life.age_minutes == base->life.age_minutes + 1 && !ctx.state->life.ended);
    assert(ctx.state->old.hunger == base->old.hunger && ctx.state->life.meals == base->life.meals);
    physical_short_a(); assert(ctx.view == Interact);
    Key(B); assert(ctx.view == Home);
    puts("PASS  one A release, footer changed, no feed/spend/reward, slot readback, six-day gap excluded");

    OpenBoarding(); Key(A); assert(ctx.state->life.boarding);
    const auto age = ctx.state->life.age_minutes;
    elapsed(4 * day);
    assert(ctx.state->life.age_minutes == age);
    OpenBoarding(); Key(A); assert(ctx.view == Home && !ctx.state->life.boarding);
    elapsed(60); assert(ctx.state->life.age_minutes == age + 1);
    puts("PASS  ordinary menu pickup still works and growth resumes");

    OpenBoarding(); Key(A);
    assert(ctx.state->life.boarding && PersistSlot(first, *ctx.state));
    auto online = wall;
    wall = 0;
    restart();
    assert(!Now() && ctx.state->life.boarding);
    physical_short_a();
    assert(!ctx.state->life.boarding && ctx.view == Home);
    elapsed(60);
    assert(ctx.state->life.age_minutes == age + 2);
    wall = online + 5 * day;
    elapsed(1);
    assert(ctx.state->life.age_minutes == age + 2 && !ctx.state->life.ended);
    puts("PASS  offline pickup does not bill five days when the clock synchronizes");

    ctx.state->life.ended = 1;
    ctx.state->life.boarding = 1;
    physical_short_a();
    assert(ctx.view == EndView && ctx.state->life.ended);
    puts("PASS  end-of-life path has priority over stale boarding flag");
}
