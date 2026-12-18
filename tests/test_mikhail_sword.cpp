#include "test.hpp"
#include "games/spikeofe_hooks.hpp"
#include "recomp/context.hpp"
#include "runtime/rom.hpp"
#include "runtime/state.hpp"

namespace {
constexpr uint32_t player = 0x1A0000, sword = 0x1F4178;
struct Machine {
    m3::RomSet roms;
    m3::Bus bus{roms};
    recomp::Context c{bus, {}};
    Machine() {
        c.mikhail_enabled = true;
        c.mikhail_fighters = 1;
        c.write32(0x10411C, 0x111480);
        c.write16(0x111490, 4);
        c.write32(player, 1);
        c.write32(player + 0x50, 0xFFF2C29C);
        c.write16(player + 0x3F02, 500);
        c.write16(player + 0x3C, 0x15E);
        c.write16(player + 0x3498, 3);
        c.write8(player + 0x349D, 2);
        c.write32(player + 0x34B4, 4);
        c.write32(sword, 0x42428400);
        c.write32(sword + 4, 0xFFF6FD34);
        c.write16(sword + 0x54, 3);
        c.write8(sword + 0x57, 0);
        c.write8(sword + 0x58, 2);
        c.cpu.gpr[14] = player;
    }
    void hook(uint32_t pc) { m3::games::spikeout_hook(c, pc, nullptr); }
    uint32_t item(uint32_t kind, uint8_t hand = 1) {
        auto& crom = roms.region(m3::RomRegionId::Crom);
        crom.resize(0x100);
        for (unsigned i = 0; i < 4; ++i) crom[0x5C + i] = static_cast<uint8_t>(kind >> ((3 - i) * 8));
        constexpr uint32_t object = sword + 0xBC;
        c.write32(object, 0x42428400);
        c.write32(object + 4, 0xFF800020);
        c.write16(object + 0x54, 4);
        c.write8(object + 0x57, 0);
        c.write8(object + 0x58, hand);
        return object;
    }
};
}

TEST_CASE("Mikhail personal sword follows final mirror without changing the motion or allocating") {
    Machine m;
    m.hook(0x20B90);
    CHECK_EQ(m.c.mikhail_controls[0].personal_sword, 3);
    m.c.write32(player, 0x02000001);
    m.c.write32(player + 0x38, 0x89AD);
    m.hook(0x20B90);
    CHECK_EQ(m.c.read32(player + 0x3498), 3u);
    CHECK_EQ(m.c.read8(player + 0x349D), 1);
    CHECK_EQ(m.c.read8(sword + 0x58), 1);
    CHECK_EQ(m.c.read32(player + 0x38), 0x89ADu);
    CHECK_EQ(m.c.read32(player), 0x02000001u);
    m.c.write32(player, 1);
    m.hook(0x20B90);
    CHECK_EQ(m.c.read32(player + 0x3498), 0x00030000u);
    CHECK_EQ(m.c.read8(sword + 0x58), 2);
    CHECK_EQ(m.c.read16(0x111490), 4);
}

TEST_CASE("Mikhail drop guards preserve the personal sword and do not exempt another weapon") {
    Machine m;
    m.hook(0x20B90);
    for (uint32_t pc : {0x3D9A4u, 0x3DA40u}) {
        m.c.cpu.gpr[3] = 3;
        m.hook(pc);
        CHECK_EQ(m.c.cpu.gpr[3], 0u);
        CHECK_EQ(m.c.read16(player + 0x3498), 3);
        m.c.cpu.gpr[3] = 4;
        m.hook(pc);
        CHECK_EQ(m.c.cpu.gpr[3], 4u);
    }
    m.c.write32(player, 0x04000001);
    m.c.cpu.gpr[31] = sword;
    m.c.cpu.gpr[3] = 0x04000001;
    m.hook(0x3A2C0);
    CHECK_EQ(m.c.cpu.gpr[3], 1u);
    CHECK_EQ(m.c.read32(player), 0x04000001u);
    for (uint32_t pc : {0x3AF24u, 0x3B0B0u}) {
        m.c.cpu.gpr[3] = 0x404;
        m.hook(pc);
        CHECK_EQ(m.c.cpu.gpr[3], 4u);
        m.c.cpu.gpr[31] = sword + 0xBC;
        m.c.cpu.gpr[3] = 0x404;
        m.hook(pc);
        CHECK_EQ(m.c.cpu.gpr[3], 0x404u);
        m.c.cpu.gpr[31] = sword;
    }
}

TEST_CASE("Mikhail retirement releases only the personal object before actor and pool reuse") {
    for (uint32_t pc : {0x1E3D8u, 0x39BDCu}) {
        Machine m;
        m.hook(0x20B90);
        m.c.mikhail_controls[0].sword_sheathed = true;
        m.c.write32(sword + 0xBC, 0x42428400);
        m.hook(pc);
        CHECK_EQ(m.c.read32(sword), 0u);
        CHECK_EQ(m.c.read8(sword + 0x57), 0xFF);
        CHECK_EQ(m.c.read32(player + 0x3498), 0u);
        CHECK_EQ(m.c.mikhail_controls[0].personal_sword, 0);
        CHECK(m.c.mikhail_controls[0].sword_sheathed);
        CHECK_EQ(m.c.read32(sword + 0xBC), 0x42428400u);
    }
}

TEST_CASE("Mikhail sword sync never overwrites another held item") {
    Machine m;
    m.hook(0x20B90);
    m.c.write16(player + 0x349A, 4);
    m.c.write8(player + 0x349D, 3);
    m.c.write32(player, 0x02000001);
    m.hook(0x20B90);
    CHECK_EQ(m.c.read32(player + 0x3498), 0x00030004u);
    CHECK_EQ(m.c.read8(sword + 0x58), 2);
}

TEST_CASE("Mikhail sword identity survives its DIY save section and expires with its owner") {
    Machine m;
    m.hook(0x20B90);
    m3::State out;
    m.c.state(out);
    m.c.mikhail_controls[0].personal_sword = 0;
    m3::State in(out.data());
    m.c.state(in);
    CHECK(in.done());
    CHECK_EQ(m.c.mikhail_controls[0].personal_sword, 3);
    m.c.write32(player, 0);
    m.c.cpu.gpr[31] = sword;
    m.c.cpu.gpr[28] = 0x42428400;
    m.hook(0x3A5AC);
    CHECK_EQ(m.c.cpu.gpr[28], 0u);
    CHECK_EQ(m.c.read32(sword), 0u);
    CHECK_EQ(m.c.mikhail_controls[0].personal_sword, 0);
}

TEST_CASE("Mikhail compatible other-hand item follows the whole mirror using its native hand binding") {
    for (uint32_t kind : {4u, 8u}) {
        Machine m;
        m.hook(0x20B90);
        const uint32_t ordinary = m.item(kind);
        m.c.write16(player + 0x349A, 4);
        m.c.write8(player + 0x349D, 3);
        m.c.write32(player + 0x34B4, kind);
        m.c.write32(player, 0x02000001);
        m.hook(0x20B90);
        CHECK_EQ(m.c.read32(player + 0x3498), 0x00040003u);
        CHECK_EQ(m.c.read8(sword + 0x58), 1);
        CHECK_EQ(m.c.read8(ordinary + 0x58), 2);
        CHECK_EQ(m.c.read8(player + 0x349D), 3);
        CHECK_EQ(m.c.read32(player + 0x34B4), kind);
        m.c.write32(player, 1);
        m.hook(0x20B90);
        CHECK_EQ(m.c.read32(player + 0x3498), 0x00030004u);
        CHECK_EQ(m.c.read8(ordinary + 0x58), 1);
        CHECK_EQ(m.c.read16(0x111490), 4);
    }
}

TEST_CASE("Mikhail requires sheathing for native sword-hand or incompatible held-item pickup") {
    for (uint32_t kind : {4u, 8u, 0x10u, 0x40u, 0x100u, 0x400u}) {
        Machine m;
        m.hook(0x20B90);
        m.item(kind);
        m.c.write16(player + 0x349E, 4);
        for (uint8_t hand : {uint8_t{1}, uint8_t{2}, uint8_t{3}}) {
            m.c.write8(player + 0x1E6B, hand);
            m.c.cpu.gpr[4] = 1;
            m.hook(0x3A98C);
            CHECK_EQ(m.c.cpu.gpr[4], (kind == 4 || kind == 8) && hand == 1 ? 1u : 0u);
            CHECK_EQ(m.c.read16(player + 0x3498), 3);
        }
        m.c.write32(sword, 0); // actual sheath completed, not just a pending request
        m.c.cpu.gpr[4] = 1;
        m.hook(0x3A98C);
        CHECK_EQ(m.c.cpu.gpr[4], 1u);
    }
}

TEST_CASE("Mikhail ordinary input selects only the ordinary weapon and restores the personal hand before dispatch") {
    Machine m;
    m.hook(0x20B90);
    m.item(8);
    m.c.write16(player + 0x349A, 4);
    m.c.write8(player + 0x349D, 3);
    m.c.write32(0x104024, player);
    m.c.cpu.gpr[25] = 0xFFF204E0;
    m.hook(0x239D8);
    CHECK_EQ(m.c.cpu.gpr[25], 0xFFF290CCu);
    CHECK_EQ(m.c.read8(player + 0x349D), 1);
    CHECK_EQ(m.c.read32(player + 0x34B4), 8u);
    m.hook(0x1EDE4);
    CHECK_EQ(m.c.read8(player + 0x349D), 3);
    CHECK_EQ(m.c.read32(player + 0x34B4), 8u);
    m.c.write16(player + 0x349A, 0); // native ordinary-item throw completed
    m.hook(0x3AE60);
    CHECK_EQ(m.c.read8(player + 0x349D), 2);
    CHECK_EQ(m.c.read32(player + 0x34B4), 4u);
}

TEST_CASE("Mikhail Continue actor retains its sword before its gameplay-active bit is enabled") {
    Machine m;
    m.hook(0x20B90);
    m.c.write32(player, 0x41100400);
    m.c.cpu.gpr[31] = sword;
    m.c.cpu.gpr[28] = 0x42028400;
    m.hook(0x3A5AC);
    CHECK_EQ(m.c.mikhail_controls[0].personal_sword, 3);
    CHECK_EQ(m.c.read16(player + 0x3498), 3);
    CHECK(m.c.cpu.gpr[28] & 0x20000);
}

TEST_CASE("Mikhail can sheath from an ordinary weapon's native idle without dropping that weapon") {
    Machine m;
    m.hook(0x20B90);
    m.item(8);
    m.c.write16(player + 0x349A, 4);
    m.c.write8(player + 0x349D, 3);
    m.c.write16(player + 0x3C, 0xBC5);
    m.c.write32(player + 0x44, 0x00400000);
    m.c.write8(0x10400A, 7);
    m.c.write32(0x104024, player);
    m.c.bus.inputs.controls2 = 0xFE;
    m.c.cpu.gpr[25] = 0xFFF290CC;
    m.hook(0x239D8);
    CHECK(m.c.mikhail_controls[0].sword_sheathed);
    CHECK_EQ(m.c.read32(player + 0x3498), 4u);
    CHECK_EQ(m.c.read32(sword), 0u);
    CHECK_EQ(m.c.read32(sword + 0xBC), 0x42428400u);
}
