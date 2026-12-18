#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
inline std::vector<uint8_t> training_fixture_state(uint64_t frame) {
    std::vector<uint8_t> state(96,7);
    const char magic[]="SPKSTATE";
    std::copy(magic,magic+8,state.begin());
    for(int i=8;i<32;++i) state[i]=0;
    state[8]=1;
    for(int i=0;i<8;++i) state[24+i]=uint8_t(frame>>(i*8));
    return state;
}

#include "runtime/state.hpp"
inline std::vector<uint8_t> training_fixture_linked(uint64_t frame,uint64_t boards) {
    m3::State state; state.tag("spikeout linked save state 1"); state.tag("link ring"); state.io(boards);
    for(uint64_t i=0;i<boards;++i) { uint64_t zero=0; for(int n=0;n<4;++n) state.io(zero); }
    for(uint64_t i=0;i<boards;++i) {
        m3::State board; board.tag("spikeout save state 1"); board.tag("ppc"); board.tag("frame timing");
        uint64_t tick=0; board.io(tick); board.io(frame); board.tag("end");
        auto bytes=board.data(); state.io(bytes);
    }
    state.tag("end"); return state.data();
}
