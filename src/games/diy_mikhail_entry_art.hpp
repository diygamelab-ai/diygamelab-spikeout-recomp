// DIY presentation only: read native roster/layout without writing guest state.
#pragma once
#include "games/mikhail_entry_art.hpp"
#include "recomp/context.hpp"
#include "runtime/tilegen.hpp"

namespace m3::games {
inline std::vector<TilegenRenderer::NativeArtPatch> diy_mikhail_entry_art(recomp::Context& c) {
    using Patch = TilegenRenderer::NativeArtPatch;
    std::vector<Patch> patches;
    // The native entry renderer itself returns while this flag is zero (0x12D18).
    // Unlike a host observer/timer, guest RAM survives waits and rollback restores.
    const auto entry_state = c.read8(0x10628C);
    if (entry_state != 1 && entry_state != 2) return patches;
    const auto group = c.read32(0x104144);
    if (group < 0x110000 || group >= 0x120000) return patches;
    const unsigned count = c.read8(group + 0x51), local_index = c.read8(0x10065B);
    if (count > 3 || local_index < 1 || local_index > 4) return patches;
    auto mikhail = [&](unsigned index) {
        const auto record = c.read32(0x140014 + index * 4);
        const auto actor = 0x1A0000 + (index - 1) * 0x4000;
        return (record >= 0x140000 && record < 0x145000 && c.read8(record + 0x25) == 4) ||
               c.read32(actor + 0x50) == 0xFFF2C29C || (c.mikhail_fighters & (1u << (index - 1)));
    };
    auto blend = [](uint32_t foreground, uint32_t background) {
        const unsigned a = foreground >> 24;
        uint32_t result = 0xFF000000;
        for (unsigned shift = 0; shift < 24; shift += 8)
            result |= std::min(255u, ((foreground >> shift) & 255) + (((background >> shift) & 255) * (255-a) + 127) / 255) << shift;
        return result;
    };
    auto patch = [](int x,int y,int w,int h) {
        Patch p{x,y,w,h,{}};
        p.under_3d = false;
        p.pixels.resize(static_cast<size_t>(w)*h,0xFFFFFFFF);
        return p;
    };
    auto finish = [&] {
        if (patches.empty()) return patches;
        // Render only native text/cursor layers into a separate host buffer. The entry
        // photos are on layer 2 above 3D, so preserving the whole top would keep the old photo.
        auto regs = c.bus.tile_regs();
        regs[0x60/4+2] &= ~0x80000000u;
        regs[0x60/4+3] &= ~0x80000000u;
        TilegenRenderer text;
        text.begin_frame();
        for (int line=0;line<384;++line) text.draw_line(c.bus.tile_ram(),regs,line);
        for (auto& p:patches)
            for (int row=0;row<p.height;++row) for (int col=0;col<p.width;++col) {
                const size_t at=static_cast<size_t>(row)*p.width+col;
                p.pixels[at]=blend(text.top()[static_cast<size_t>(p.y+row)*496+p.x+col],p.pixels[at]);
            }
        return patches;
    };
    const bool own_mikhail = c.diy_art_choice_known ? c.diy_art_choice_mikhail
        : c.read8(0x140125) == 4 || mikhail(local_index);
    if (own_mikhail) {
        // The native full-body maps bake the fighter into a monochrome spotlight.
        // Their first/last scanlines are clean background; retain its native edge shades.
        std::vector<uint32_t> native(512*512);
        TilegenRenderer::draw_map(c.bus.tile_ram(),c.bus.tile_regs(),2,native);
        auto body = patch(0,0,288,384);
        for (int y=0;y<384;++y) for (int x=0;x<288;++x) {
            uint32_t background=0xFF000000;
            for (unsigned shift=0;shift<24;shift+=8) {
                const unsigned top=(native[x]>>shift)&255, bottom=(native[383*512+x]>>shift)&255;
                background |= ((top*(383-y)+bottom*y+191)/383)<<shift;
            }
            const size_t at=static_cast<size_t>(y)*288+x;
            body.pixels[at]=blend(kMikhailEntryFullbody[at],background);
            // The original ampersand is part of the background map, not the fighter.
            if (x>=232 && y>=144 && y<202)
                body.pixels[at]=native[static_cast<size_t>(y)*512+x];
        }
        patches.push_back(std::move(body));
    }
    if (!count) return finish();
    std::array<unsigned,3> others{};
    unsigned found=0;
    const unsigned total=std::min(4u,static_cast<unsigned>(c.read8(0x10065A)));
    const auto group_id=c.read16(0x140100+0x3C);
    for (unsigned index=1;index<=total;++index) {
        if (index==local_index) continue;
        const auto record=c.read32(0x140014+index*4);
        if (record>=0x140000 && record<0x145000 && c.read16(record+0x3C)==group_id && found<others.size())
            others[found++]=index;
    }
    // Exact native ordering matters when White and Mikhail share a placeholder ID.
    if (found!=count) return finish();
    const auto extent=c.read32(0x8F4B0+(count-1)*4);
    const int w=static_cast<int>((extent>>8)&255)*8,h=static_cast<int>(extent&255)*8;
    if (w<=0 || h<=0 || w>208 || h>264) return finish();
    for (unsigned i=0;i<count;++i) {
        if (!mikhail(others[i])) continue;
        const auto position=0x8F4D4+(count-1)*12+i*4;
        const int x=c.read8(position)*8,y=c.read8(position+1)*8;
        if (x<288 || x+w>496 || y+h>384) continue;
        auto head=patch(x,y,w,h);
        const int side=std::min(w,h),left=(w-side)/2,top=(h-side)/2;
        for (int row=0;row<side;++row) for (int col=0;col<side;++col) {
            const auto pixel=kMikhailEntryPortrait[static_cast<size_t>(row*128/side)*128+col*128/side];
            head.pixels[static_cast<size_t>(row+top)*w+col+left]=blend(pixel,0xFFFFFFFF);
        }
        patches.push_back(std::move(head));
    }
    return finish();
}
} // namespace m3::games
