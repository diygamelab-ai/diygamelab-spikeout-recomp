// DIY delivery storage helpers; no ownership of original recording files.
#pragma once
#include "instance_session.hpp"
#include "report_lock.hpp"
#include "runtime/netboard.hpp"
#include "runtime/state.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <optional>
#include <span>
#include <string>
namespace tools::delivery {
namespace fs=std::filesystem;
inline bool sync_file(const fs::path& path) {
#ifdef _WIN32
    const auto handle=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE) return false;
    const bool flushed=FlushFileBuffers(handle)!=0; CloseHandle(handle); return flushed;
#else
    const int fd=::open(path.c_str(),O_RDONLY|O_CLOEXEC);
    if(fd<0) return false;
    const bool flushed=::fsync(fd)==0; ::close(fd); return flushed;
#endif
}
inline bool publish_file(const fs::path& temp, const fs::path& path) {
    if(!sync_file(temp)) return false;
#ifdef _WIN32
    return MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
    std::error_code error; fs::rename(temp,path,error); if(error) return false;
    const int parent=::open(path.parent_path().c_str(),O_RDONLY|O_CLOEXEC);
    if(parent<0) return false;
    const bool committed=::fsync(parent)==0; ::close(parent); return committed;
#endif
}
inline std::string read_all(const fs::path& path) {
    std::ifstream file(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
inline bool copy_write(const fs::path& path, const std::string& bytes) {
    auto temp = path; temp += ".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) return false;
#ifdef _WIN32
    const auto handle=CreateFileW(temp.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (handle==INVALID_HANDLE_VALUE) return false;
    const bool flushed=FlushFileBuffers(handle)!=0; CloseHandle(handle); if (!flushed) return false;
    return MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    const int fd=::open(temp.c_str(),O_RDONLY|O_CLOEXEC);
    if (fd<0) return false;
    const bool flushed=::fsync(fd)==0; ::close(fd); if (!flushed) return false;
    std::error_code error;
    fs::rename(temp,path,error); if (error) return false;
    const int parent=::open(path.parent_path().c_str(),O_RDONLY|O_CLOEXEC);
    if (parent<0) return false;
    const bool committed=::fsync(parent)==0; ::close(parent); return committed;
#endif
}

// Validate our copy of the published SPKSTATE header without loading or altering the recorder.
inline std::optional<uint64_t> state_frame(std::span<const uint8_t> bytes) {
    if (bytes.size() < 32 || std::memcmp(bytes.data(), "SPKSTATE", 8)) return {};
    auto word = [&](size_t at) { uint64_t v = 0; for (int i=0;i<8;++i) v |= uint64_t(bytes[at+i]) << (8*i); return v; };
    const auto version = word(8);
    if (version == 1) return word(24);
    const size_t header = version == 2 ? 48 : version == 3 ? 64 : 0;
    if (!header || bytes.size() < header) return {};
    uint64_t a=0x9E3779B97F4A7C15ull, b=0;
    size_t i=header;
    for (; i+8<=bytes.size(); i+=8) { a=(a^word(i))*0x100000001B3ull; b+=a; }
    for (; i<bytes.size(); ++i) { a=(a^bytes[i])*0x100000001B3ull; b+=a; }
    if ((a ^ (b*0xC2B2AE3D27D4EB4Full) ^ (bytes.size()-header)) != word(40)) return {};
    return word(32);
}
// Native Network Play files contain the original linked-board state, not SPKSTATE.
inline uint32_t input_boards(std::string_view inputs) {
    if(inputs.size()<24) return 0;
    uint32_t n=0; for(int i=0;i<4;++i) n|=uint32_t(uint8_t(inputs[12+i]))<<(8*i);
    return n>=1 && n<=4 ? n : 0;
}
inline std::optional<uint64_t> network_frame(std::span<const uint8_t> bytes,uint32_t boards) {
    if(!boards || boards>4) return {};
    try {
        m3::State state(bytes); state.tag("spikeout linked save state 1");
        m3::LinkRing ring(boards); ring.cut_state(state);
        std::optional<uint64_t> frame;
        constexpr char board_tag[]="spikeout save state 1", timing_tag[]="frame timing";
        for(uint32_t i=0;i<boards;++i) {
            std::vector<uint8_t> board; state.io(board);
            if(board.size()<sizeof(board_tag)+sizeof(timing_tag)+16 ||
               std::memcmp(board.data(),board_tag,sizeof(board_tag)) ||
               board.size()<4 || std::memcmp(board.data()+board.size()-4,"end",4)) return {};
            // Timing follows the CPU fields (and optional DIY CPU fields), before the board's large RAM buffers.
            const auto end=board.begin()+std::min<size_t>(board.size(),4096);
            const auto tag=std::search(board.begin()+sizeof(board_tag),end,timing_tag,timing_tag+sizeof(timing_tag));
            if(tag==end || size_t(board.end()-tag)<sizeof(timing_tag)+16) return {};
            const auto at=size_t(tag-board.begin())+sizeof(timing_tag)+8;
            uint64_t value=0; for(int b=0;b<8;++b) value|=uint64_t(board[at+b])<<(8*b);
            if(frame && *frame!=value) return {};
            frame=value;
        }
        state.tag("end"); if(!state.done()) return {};
        return frame;
    } catch(const std::exception&) { return {}; }
}
inline std::string copy_digest(const std::string& bytes) {
    std::array<uint8_t,64> hash{};
    crypto_blake2b(hash.data(), hash.size(), reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    return lock::hex(hash.data(), hash.size());
}

} // namespace tools::delivery
