// Exercise the production board-state and rollback loaders, then enter the
// actual course observer before any frame-end callback can refresh its cache.
#include "test.hpp"
#include "game_setup.hpp"
#include "games/spikeofe_test_course.hpp"
#include "runtime/snapshots.hpp"

#include <algorithm>
#include <array>
#include <memory>

namespace {
constexpr uint32_t progress = 0x5A7F40, pause = 0x80000000;
constexpr std::array<uint32_t, 6> hooks{0x4B494, 0x5B248, 0x5B5C8, 0x5B5FC, 0x5B95C, 0x5BB44};
struct HookFinished {};
void first_block(recomp::Context& c) {
    // Same tick/observer order as a generated block; stop before guest
    // instructions so cache restoration is checked independently of the ROM.
    c.tick(c.cpu.pc, 1);
    c.hook(c.cpu.pc);
    throw HookFinished{};
}
const std::array<recomp::FunctionEntry, 6> functions{{
    {hooks[0], first_block}, {hooks[1], first_block}, {hooks[2], first_block},
    {hooks[3], first_block}, {hooks[4], first_block}, {hooks[5], first_block}}};

struct Scenario {
    uint8_t section;
    bool ready = false, leaving = false, local_continue = false, remote_continue = false, awaiting = false;
    bool original_area = false;
};
constexpr std::array scenarios{
    Scenario{22}, Scenario{17}, Scenario{22, true, false, true},
    Scenario{17, true, false, false, true}, Scenario{22, true, false, false, false, true},
    Scenario{17, false, true}, Scenario{0}, Scenario{22, false, false, false, false, false, true},
    Scenario{22, true}};

struct Cabinet {
    m3::RomSet rom;
    std::unique_ptr<m3::Bus> bus = std::make_unique<m3::Bus>(rom);
    recomp::Context c{*bus, functions};
    recomp::FrameTiming timing;
    m3::games::TestCourse course;
    unsigned frame_ends = 0;
    bool linked_;
    explicit Cabinet(bool linked = true) : linked_(linked) {
        c.set_scheduler(&timing);
        course.install(c, false, linked);
        timing.on_frame_end = [&] { ++frame_ends; course.frame_end(*bus, timing.frames()); };
        c.blocks = 1;
    }
    void seed(Scenario s, uint32_t pc, bool linked) {
        bus->write32(progress, s.section ? 0x54435253 : 0);
        bus->write8(progress + 29, s.section);
        bus->write8(progress + 30, s.ready);
        bus->write8(progress + 31, s.leaving);
        bus->write8(0x10400A, 7);
        bus->write8(0x10402D, s.original_area ? 86 : linked && s.section == 22 ? 75 : s.section);
        bus->write32(0x11BAD4, pause);
        bus->write32(0x106004, s.local_continue ? 0x100 : 0);
        bus->write32(0x140018, 0x140100);
        bus->write32(0x140300, s.remote_continue ? 2 : 0);
        bus->write32(0x1A0000, s.awaiting ? 0x4001 : 0);
        bus->write16(0x1A3F02, s.awaiting ? 500 : 0);
        c.cpu.pc = pc;
        c.cpu.gpr[3] = c.cpu.gpr[4] = pause | 0x1234;
        c.cpu.gpr[7] = 1;
    }
    void warm() {
        // The native Area-entry observer already reads progress. Give it the
        // current Area so it neither transitions nor rewrites the fixture RAM.
        const auto r3 = c.cpu.gpr[3];
        const auto section = bus->read8(progress + 29);
        c.cpu.gpr[3] = linked_ && section == 22 ? 75 : section;
        c.hook(0x59C7C);
        c.cpu.gpr[3] = r3;
    }
    void walk(m3::State& s) { tools::board_state(s, c, timing, {}); }
    void first() {
        try { c.run(c.cpu.pc, true); CHECK(false); }
        catch (const HookFinished&) {}
        CHECK_EQ(frame_ends, 0u);
        CHECK_EQ(timing.frames(), 0u);
    }
};

void same(Cabinet& a, Cabinet& b) {
    CHECK(a.c.cpu.gpr == b.c.cpu.gpr);
    CHECK_EQ(a.c.cpu.cr, b.c.cpu.cr);
    CHECK_EQ(a.c.cycles(), b.c.cycles());
    CHECK(std::equal(a.bus->ram().begin(), a.bus->ram().end(), b.bus->ram().begin()));
    CHECK_EQ(a.bus->read32(0x11BAD4), pause);
}

void check(bool rollback) {
    unsigned cases = 0;
    for (bool linked : {false, true}) {
        for (const auto s : scenarios) {
            for (uint32_t pc : hooks) {
                Cabinet reference(linked), restored(linked);
                reference.seed(s, pc, linked);
                m3::State saved;
                reference.walk(saved);
                reference.warm();
                if (rollback) {
                    m3::State input(std::span<const uint8_t>{saved.data()});
                    restored.walk(input);
                    m3::Snapshots snapshots(2);
                    snapshots.compare_only(true);
                    auto walk = [&](m3::State& state) { restored.walk(state); };
                    snapshots.save(1, walk);
                    // The later frame leaves an incompatible cached section
                    // and leaving flag behind when only guest state is rewound.
                    restored.seed(Scenario{s.section == 22 ? uint8_t{17} : uint8_t{22}, false, true}, pc, linked);
                    restored.warm();
                    snapshots.save(2, walk);
                    snapshots.restore(1, walk);
                    CHECK_EQ(snapshots.load_writes(), std::size_t{0});
                } else {
                    m3::State input(std::span<const uint8_t>{saved.data()});
                    restored.walk(input);
                }
                reference.first();
                restored.first();
                same(reference, restored);
                // Positive oracle: battle entry must bypass the pause tests;
                // a zero-initialized cache cannot make both sides silently pass.
                if (linked && s.section && !s.ready && !s.leaving && !s.original_area) {
                    if (pc == 0x5B5FC) CHECK_EQ(restored.c.cpu.gpr[7], 0x04000001u);
                    else CHECK_EQ(restored.c.cpu.gpr[pc == 0x5B248 ? 3 : 4], 0x1234u);
                }
                ++cases;
            }
        }
    }
    std::printf("    %u %s cases: first hook before frame end; CPU and full RAM match\n",
                cases, rollback ? "rollback" : "host-state load");
}
} // namespace

TEST_CASE("Christmas entry: first hook after loading host state") { check(false); }
TEST_CASE("Christmas entry: first hook after rollback restoration") { check(true); }
