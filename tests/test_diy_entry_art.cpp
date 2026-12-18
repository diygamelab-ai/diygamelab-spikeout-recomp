#include "test.hpp"
#include "games/diy_mikhail_entry_art.hpp"
#include "games/spikeofe_hooks.hpp"
#include "runtime/state.hpp"
namespace {
struct Entry {
    m3::RomSet roms;
    m3::Bus bus{roms};
    recomp::Context c{bus,{}};
    Entry(unsigned others) {
        c.mikhail_enabled=true;
        c.write8(0x10628C,1);
        c.write32(0x104144,0x110000);
        c.write8(0x110051,static_cast<uint8_t>(others));
        c.write8(0x10065A,static_cast<uint8_t>(others+1));
        c.write8(0x10065B,1);
        c.write16(0x14013C,0x100);
        for (unsigned index=1;index<=others+1;++index) {
            const auto record=0x141000+index*0x100;
            c.write32(0x140014+index*4,record);
            c.write16(record+0x3C,0x100);
            c.write8(record+0x25,1); // Native White placeholder: never sufficient to infer Mikhail.
        }
        constexpr uint32_t extents[]{0x1A21,0x1014,0x0E0D};
        constexpr uint32_t positions[][3]{{0x24042425,0,0},{0x28022416,0x2818242C,0},{0x2A01240E,0x2A10241D,0x2A1F242C}};
        for(unsigned n=0;n<3;++n) {
            c.write32(0x8F4B0+n*4,extents[n]);
            for(unsigned i=0;i<3;++i)c.write32(0x8F4D4+n*12+i*4,positions[n][i]);
        }
    }
};
}
TEST_CASE("DIY entry: unknown White placeholders never become Mikhail portraits") {
    Entry e(1);
    CHECK(m3::games::diy_mikhail_entry_art(e.c).empty());
}
TEST_CASE("DIY entry: native one two and three teammate layouts retain slot ordering") {
    constexpr int widths[]{208,128,112},heights[]{264,160,104};
    for(unsigned n=1;n<=3;++n) {
        Entry e(n);
        e.c.write8(0x141000+(n+1)*0x100+0x25,4);
        const auto p=m3::games::diy_mikhail_entry_art(e.c);
        CHECK_EQ(p.size(),1u);
        if(p.empty())continue;
        CHECK_EQ(p[0].width,widths[n-1]);CHECK_EQ(p[0].height,heights[n-1]);
        CHECK_EQ(p[0].x,static_cast<int>(e.c.read8(0x8F4D4+(n-1)*12+(n-1)*4))*8);
        CHECK_EQ(p[0].y,static_cast<int>(e.c.read8(0x8F4D4+(n-1)*12+(n-1)*4+1))*8);
        CHECK(!p[0].under_3d);
    }
}
TEST_CASE("DIY entry: own cutout is independent of unknown teammate identity") {
    Entry e(1);e.c.write8(0x140125,4);
    const auto p=m3::games::diy_mikhail_entry_art(e.c);
    CHECK_EQ(p.size(),1u);
    if(!p.empty()){CHECK_EQ(p[0].width,288);CHECK_EQ(p[0].height,384);}
    e.c.write8(0x10628C,0);
    CHECK(m3::games::diy_mikhail_entry_art(e.c).empty());
}
TEST_CASE("DIY static portraits: season does not change selection or Continue photos") {
    Entry e(0);e.c.write8(0x10628C,0);e.c.bus.inputs.controls2=0x7F;e.c.mikhail_cursor=true;
    e.c.write16(0x104008,0x0501);
    const auto normal=m3::games::native_character_art(e.c,false);
    const auto seasonal=m3::games::native_character_art(e.c,true);
    CHECK_EQ(normal.size(),seasonal.size());
    for(size_t i=0;i<normal.size() && i<seasonal.size();++i)CHECK(normal[i].pixels==seasonal[i].pixels);
    e.c.write16(0x104008,0x0709);e.c.write32(0x106004,0x200);
    const auto cont=m3::games::native_character_art(e.c,false);
    const auto santa_cont=m3::games::native_character_art(e.c,true);
    CHECK(!cont.empty());CHECK_EQ(cont.size(),santa_cont.size());
    for(size_t i=0;i<cont.size() && i<santa_cont.size();++i)CHECK(cont[i].pixels==santa_cont[i].pixels);
}
TEST_CASE("DIY selection background preserves an existing native foreground pixel") {
    std::vector<uint8_t> ram(0x120000);
    auto put=[&](size_t at,uint32_t value){for(unsigned b=0;b<4;++b)ram[at+b]=static_cast<uint8_t>(value>>(b*8));};
    std::array<uint32_t,64> regs{};
    regs[0x20/4]=(1u<<12)|(1u<<8);regs[0x60/4]=0x80000000;
    put(0xF8000,0x00110000);put(0x22*32,0x11111111);
    put(0x100000+0x11*4,0x03FF);put(0xF7000,0xFFFF0000);
    m3::TilegenRenderer renderer;
    m3::TilegenRenderer::NativeArtPatch patch{0,0,8,1,std::vector<uint32_t>(8,0xFFFFFFFF)};
    patch.under_3d=true;patch.preserve_foreground=true;
    renderer.begin_frame(true);renderer.set_native_art({patch});renderer.draw_line(ram,regs,0);
    CHECK_EQ(renderer.top()[0],0xFFFFFF00u);
    CHECK_EQ(renderer.broadcast_top()[0],0xFFFFFF00u);
    CHECK_EQ(renderer.bottom()[0],0xFFFFFFFFu);
}

TEST_CASE("DIY entry: choosing White overrides an old Mikhail actor") {
    Entry e(0);e.c.write32(0x1A0050,0xFFF2C29C);
    e.c.diy_art_choice_known=true;e.c.diy_art_choice_mikhail=false;
    CHECK(m3::games::diy_mikhail_entry_art(e.c).empty());
}
TEST_CASE("DIY entry: confirmed Mikhail actor does not replace another White placeholder") {
    Entry e(2);
    e.c.write32(0x1A8000+0x50,0xFFF2C29C); // Third cabinet known, second remains unknown White.
    const auto p=m3::games::diy_mikhail_entry_art(e.c);
    CHECK_EQ(p.size(),1u);
    if(!p.empty()){CHECK_EQ(p[0].x,320);CHECK_EQ(p[0].y,192);}
}

TEST_CASE("DIY entry: long native waits do not expire confirmed artwork") {
    Entry e(1);e.c.write8(0x140125,4);e.c.write32(0x1A4050,0xFFF2C29C);
    const auto before=m3::games::diy_mikhail_entry_art(e.c);
    e.c.limit_blocks(100);e.c.tick(0,7000000);
    const auto after=m3::games::diy_mikhail_entry_art(e.c);
    CHECK_EQ(before.size(),2u);CHECK_EQ(after.size(),before.size());
    for(size_t i=0;i<before.size() && i<after.size();++i)CHECK(before[i].pixels==after[i].pixels);
}
TEST_CASE("DIY entry: restored host caches do not hide a still active native entry screen") {
    Entry e(1);e.c.write32(0x1A0050,0xFFF2C29C);e.c.write32(0x1A4050,0xFFF2C29C);
    const auto before=m3::games::diy_mikhail_entry_art(e.c);
    m3::State saved;e.c.state(saved);
    m3::State loaded(saved.data());e.c.state(loaded);
    const auto after=m3::games::diy_mikhail_entry_art(e.c);
    CHECK_EQ(before.size(),2u);CHECK_EQ(after.size(),before.size());
    for(size_t i=0;i<before.size() && i<after.size();++i)CHECK(before[i].pixels==after[i].pixels);
    e.c.write8(0x10628C,0);CHECK(m3::games::diy_mikhail_entry_art(e.c).empty());
}
TEST_CASE("DIY entry: four confirmed Mikhail pictures remain stable through waits and restores") {
    Entry e(3);e.c.write8(0x140125,4);
    for(unsigned index=2;index<=4;++index)e.c.write8(0x141000+index*0x100+0x25,4);
    const auto before=m3::games::diy_mikhail_entry_art(e.c);CHECK_EQ(before.size(),4u);
    e.c.limit_blocks(100);e.c.tick(0,7000000);
    m3::State saved;e.c.state(saved);m3::State loaded(saved.data());e.c.state(loaded);
    e.c.write8(0x10628C,2);
    const auto after=m3::games::diy_mikhail_entry_art(e.c);CHECK_EQ(after.size(),4u);
    for(size_t i=0;i<before.size() && i<after.size();++i)CHECK(before[i].pixels==after[i].pixels);
    e.c.write8(0x10628C,0);CHECK(m3::games::diy_mikhail_entry_art(e.c).empty());
}
