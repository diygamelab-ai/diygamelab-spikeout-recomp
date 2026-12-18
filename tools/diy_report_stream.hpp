// DIY file delivery only. Original recording and SPKLOCK1 helpers stay unchanged.
#pragma once
#include "delivery_files.hpp"
#include "net_record.hpp"
#include <zstd.h>
#include <array>
#include <functional>
#include <limits>
#include <stdexcept>

namespace tools::diy_report_stream {
namespace fs=std::filesystem;
constexpr size_t block=64*1024;
inline void require(bool ok) { if(!ok) throw std::runtime_error("Incomplete DIY report file"); }
inline uint64_t le(const uint8_t* p,unsigned n) { uint64_t v=0;for(unsigned i=0;i<n;++i)v|=uint64_t(p[i])<<(8*i);return v; }
inline void put(std::ostream& out,uint64_t v,unsigned n) { for(unsigned i=0;i<n;++i)out.put(char(v>>(8*i)));require(bool(out)); }
inline void consume(const fs::path& path,uint64_t count,const std::function<void(const uint8_t*,size_t)>& fn,uint64_t offset=0,
                    const std::function<bool()>& idle = {}) {
    require(!idle || idle());
    std::ifstream in(path,std::ios::binary);require(bool(in));in.seekg(static_cast<std::streamoff>(offset));
    std::array<uint8_t,block> bytes{};
    while(count) { require(!idle || idle()); const auto n=static_cast<size_t>(std::min<uint64_t>(count,bytes.size()));
        require(bool(in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(n))));fn(bytes.data(),n);count-=n; }
}
struct Range { uint64_t bytes=0,first=0,last=0;uint32_t boards=0; };
inline Range input_range(const fs::path& path) {
    std::array<uint8_t,24> h{};std::ifstream in(path,std::ios::binary);if(!in.read(reinterpret_cast<char*>(h.data()),h.size()))return {};
    if(std::memcmp(h.data(),net_record::kMagic,8))return {};
    const auto version=le(h.data()+8,4),boards=le(h.data()+12,4),first=le(h.data()+16,8);
    if((version!=1&&version!=2)||!boards||boards>4)return {};
    uint64_t remaining=fs::file_size(path)-24,frames=0,used=0;const uint64_t base=4*boards;
    if(version==1) { frames=remaining/base;used=frames*base; }
    else {
        const uint64_t before=(120-first%120)%120;
        const auto initial=std::min(before,remaining/base);frames=initial;used=initial*base;remaining-=used;
        if(initial==before) {
            const uint64_t groups=remaining/(122*base);frames+=120*groups;used+=groups*122*base;remaining%=122*base;
            if(remaining>=3*base) { const auto tail=1+(remaining-3*base)/base;frames+=tail;used+=(tail+2)*base; }
        }
    }
    if(!frames||frames-1>std::numeric_limits<uint64_t>::max()-first)return {};
    return {24+used,first,first+frames-1,static_cast<uint32_t>(boards)};
}
// Original native room states have a fixed emulator-defined bound, independent of replay duration.
inline std::vector<uint8_t> state_bytes(const fs::path& path, const std::function<bool()>& idle = {}) {
    ZSTD_DStream* stream=ZSTD_createDStream();require(stream!=nullptr);
    struct Free { ZSTD_DStream* p;~Free(){ZSTD_freeDStream(p);} } free{stream};
    require(!ZSTD_isError(ZSTD_initDStream(stream)));std::vector<uint8_t> result;
    std::array<uint8_t,block> output{};size_t left=1;
    consume(path,fs::file_size(path),[&](const uint8_t* p,size_t n) {
        ZSTD_inBuffer input{p,n,0};
        while(input.pos<input.size) {
            ZSTD_outBuffer out{output.data(),output.size(),0};left=ZSTD_decompressStream(stream,&out,&input);
            require(!ZSTD_isError(left)&&out.pos<=net::kMaxRoomState-result.size());
            result.insert(result.end(),output.begin(),output.begin()+static_cast<std::ptrdiff_t>(out.pos));
        }
    }, 0, idle);require(left==0);return result;
}
inline uint32_t crc_update(uint32_t c,const uint8_t* data,size_t n) {
    static const auto table=[] {std::array<uint32_t,256> t{};for(uint32_t i=0;i<256;++i){auto v=i;for(int j=0;j<8;++j)v=(v>>1)^((v&1)?0xedb88320u:0);t[i]=v;}return t;}();
    for(size_t i=0;i<n;++i)c=table[(c^data[i])&255]^(c>>8);return c;
}
// Same X25519 / XChaCha20-Poly1305, same header and MAC as lock::seal/open.
// A streaming AEAD message, not a sequence of independently locked fragments.
inline void crypt_file(const fs::path& from,const fs::path& to,const lock::Key& owner,uint64_t plain_size, const std::function<bool()>& idle = {}) {
    require(!idle || idle());
    std::array<uint8_t,lock::kHead> head{};std::copy(lock::kMagic,lock::kMagic+8,head.begin());
    std::array<uint8_t,32> secret{},raw{},key{};std::array<uint8_t,24> nonce{};
    struct Wipe { void* p;size_t n;~Wipe(){crypto_wipe(p,n);} } w1{secret.data(),32},w2{raw.data(),32},w3{key.data(),32};
    require(lock::random_bytes(secret.data(),secret.size()));
    require(lock::random_bytes(nonce.data(),nonce.size()));
    crypto_x25519_public_key(head.data()+8,secret.data());crypto_x25519(raw.data(),secret.data(),owner.data());
    key=lock::detail::shared_key(raw.data(),head.data()+8,owner.data());std::copy(nonce.begin(),nonce.end(),head.begin()+40);
    crypto_aead_ctx ctx;crypto_aead_init_x(&ctx,key.data(),nonce.data());Wipe w4{&ctx,sizeof(ctx)};
    std::array<uint8_t,64> auth{};Wipe w5{auth.data(),auth.size()};crypto_chacha20_djb(auth.data(),nullptr,auth.size(),ctx.key,ctx.nonce,0);
    crypto_poly1305_ctx poly;Wipe w6{&poly,sizeof(poly)};crypto_poly1305_init(&poly,auth.data());
    std::array<uint8_t,16> zero{};crypto_poly1305_update(&poly,head.data(),40);crypto_poly1305_update(&poly,zero.data(),8);
    std::ofstream out(to,std::ios::binary|std::ios::trunc);require(bool(out));out.write(reinterpret_cast<const char*>(head.data()),head.size());
    std::array<uint8_t,block> encrypted{};uint64_t counter=1;
    consume(from,plain_size,[&](const uint8_t* p,size_t n){
        counter=crypto_chacha20_djb(encrypted.data(),p,n,ctx.key,ctx.nonce,counter);
        crypto_poly1305_update(&poly,encrypted.data(),n);out.write(reinterpret_cast<const char*>(encrypted.data()),static_cast<std::streamsize>(n));require(bool(out));
    }, 0, idle);
    crypto_poly1305_update(&poly,zero.data(),(16-plain_size%16)%16);
    std::array<uint8_t,16> lengths{};lengths[0]=40;for(int i=0;i<8;++i)lengths[8+i]=uint8_t(plain_size>>(8*i));
    crypto_poly1305_update(&poly,lengths.data(),lengths.size());crypto_poly1305_final(&poly,head.data()+64);
    out.seekp(64);out.write(reinterpret_cast<const char*>(head.data()+64),16);out.close();require(bool(out));
}
inline bool unlock_file(const fs::path& from,const fs::path& to,const lock::Key& secret) {
    const auto temp=fs::path(to.string()+".decrypting");
    try {
        std::array<uint8_t,lock::kHead> h{};std::ifstream in(from,std::ios::binary);
        require(bool(in.read(reinterpret_cast<char*>(h.data()),h.size()))&&std::memcmp(h.data(),lock::kMagic,8)==0);
        const uint64_t size=fs::file_size(from)-h.size();lock::Key public_key{},raw{},key{};
        struct Wipe {void* p;size_t n;~Wipe(){crypto_wipe(p,n);}} w1{raw.data(),32},w2{key.data(),32};
        crypto_x25519_public_key(public_key.data(),secret.data());crypto_x25519(raw.data(),secret.data(),h.data()+8);
        key=lock::detail::shared_key(raw.data(),h.data()+8,public_key.data());
        crypto_aead_ctx ctx;crypto_aead_init_x(&ctx,key.data(),h.data()+40);Wipe w3{&ctx,sizeof(ctx)};
        std::array<uint8_t,64> auth{};Wipe w4{auth.data(),auth.size()};crypto_chacha20_djb(auth.data(),nullptr,64,ctx.key,ctx.nonce,0);
        crypto_poly1305_ctx poly;Wipe w5{&poly,sizeof(poly)};crypto_poly1305_init(&poly,auth.data());std::array<uint8_t,16> zero{};
        crypto_poly1305_update(&poly,h.data(),40);crypto_poly1305_update(&poly,zero.data(),8);
        // Authenticate the entire ciphertext before creating any plaintext output.
        consume(from,size,[&](const uint8_t* p,size_t n){crypto_poly1305_update(&poly,p,n);},h.size());
        crypto_poly1305_update(&poly,zero.data(),(16-size%16)%16);std::array<uint8_t,16> lengths{},mac{};lengths[0]=40;
        for(int i=0;i<8;++i)lengths[8+i]=uint8_t(size>>(8*i));crypto_poly1305_update(&poly,lengths.data(),16);crypto_poly1305_final(&poly,mac.data());
        require(crypto_verify16(mac.data(),h.data()+64)==0);
        crypto_poly1305_init(&poly,auth.data());crypto_poly1305_update(&poly,h.data(),40);crypto_poly1305_update(&poly,zero.data(),8);
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);require(bool(out));std::array<uint8_t,block> plain{};uint64_t counter=1;
        fs::permissions(temp,fs::perms::owner_read|fs::perms::owner_write,fs::perm_options::replace);
        consume(from,size,[&](const uint8_t* p,size_t n){crypto_poly1305_update(&poly,p,n);counter=crypto_chacha20_djb(plain.data(),p,n,ctx.key,ctx.nonce,counter);
            out.write(reinterpret_cast<const char*>(plain.data()),static_cast<std::streamsize>(n));require(bool(out));},h.size());
        crypto_poly1305_update(&poly,zero.data(),(16-size%16)%16);crypto_poly1305_update(&poly,lengths.data(),16);crypto_poly1305_final(&poly,mac.data());
        require(crypto_verify16(mac.data(),h.data()+64)==0);
        out.close();require(bool(out));return delivery::publish_file(temp,to);
    } catch(...) {std::error_code ec;fs::remove(temp,ec);return false;}
}
struct Entry {std::string name,text;fs::path file;uint64_t size=0,offset=0;uint32_t crc=0;};
inline bool zip64(const fs::path& path,std::vector<Entry> entries, const std::function<bool()>& idle = {}) {
    try {
        require(!idle || idle());
        std::ofstream out(path,std::ios::binary|std::ios::trunc);require(bool(out));
        for(auto& e:entries) {
            require(!idle || idle());
            e.size=e.file.empty()?e.text.size():fs::file_size(e.file);e.offset=static_cast<uint64_t>(out.tellp());uint32_t crc=0xffffffff;
            if(e.file.empty())crc=crc_update(crc,reinterpret_cast<const uint8_t*>(e.text.data()),e.text.size());
            else consume(e.file,e.size,[&](const uint8_t* p,size_t n){crc=crc_update(crc,p,n);}, 0, idle);e.crc=crc^0xffffffff;
            put(out,0x04034b50,4);put(out,45,2);put(out,0x800,2);put(out,0,2);put(out,0,2);put(out,0x21,2);
            put(out,e.crc,4);put(out,0xffffffff,4);put(out,0xffffffff,4);put(out,e.name.size(),2);put(out,20,2);out<<e.name;
            put(out,1,2);put(out,16,2);put(out,e.size,8);put(out,e.size,8);
            if(e.file.empty())out.write(e.text.data(),static_cast<std::streamsize>(e.text.size()));
            else consume(e.file,e.size,[&](const uint8_t* p,size_t n){out.write(reinterpret_cast<const char*>(p),static_cast<std::streamsize>(n));require(bool(out));}, 0, idle);
        }
        const auto start=static_cast<uint64_t>(out.tellp());
        for(const auto& e:entries) {
            put(out,0x02014b50,4);put(out,45,2);put(out,45,2);put(out,0x800,2);put(out,0,2);put(out,0,2);put(out,0x21,2);put(out,e.crc,4);
            put(out,0xffffffff,4);put(out,0xffffffff,4);put(out,e.name.size(),2);put(out,28,2);put(out,0,2);put(out,0,2);put(out,0,2);put(out,0,4);put(out,0xffffffff,4);out<<e.name;
            put(out,1,2);put(out,24,2);put(out,e.size,8);put(out,e.size,8);put(out,e.offset,8);
        }
        const auto end=static_cast<uint64_t>(out.tellp());
        put(out,0x06064b50,4);put(out,44,8);put(out,45,2);put(out,45,2);put(out,0,4);put(out,0,4);put(out,entries.size(),8);put(out,entries.size(),8);put(out,end-start,8);put(out,start,8);
        put(out,0x07064b50,4);put(out,0,4);put(out,end,8);put(out,1,4);
        put(out,0x06054b50,4);put(out,0,2);put(out,0,2);put(out,0xffff,2);put(out,0xffff,2);put(out,0xffffffff,4);put(out,0xffffffff,4);put(out,0,2);
        out.close();return bool(out);
    }catch(...){return false;}
}
inline int unlock_command(int argc,char** argv) {
    std::vector<fs::path> paths;std::string keyfile;
    for(int i=1;i<argc;++i) {const std::string_view arg=argv[i];if(arg=="--report-key"&&i+1<argc)keyfile=argv[++i];
        else if(arg=="--unlock")while(i+1<argc&&argv[i+1][0]!='-')paths.emplace_back(argv[++i]);}
    if(paths.empty())return -1;
    auto text=delivery::read_all(keyfile);if(text.starts_with("spikeout")){const auto p=text.find('\n');if(p!=std::string::npos)text.erase(0,p+1);}
    auto secret=lock::key_from_hex(text);crypto_wipe(text.data(),text.size());if(!secret){std::fprintf(stderr,"DIY unlock: existing private key required\n");return 1;}
    int failed=0;for(const auto& path:paths){auto to=path; if(to.extension()==".locked")to.replace_extension();else to+=".unlocked";
        const bool ok=unlock_file(path,to,*secret);std::printf("DIY unlock: %s: %s\n",path.string().c_str(),ok?"opened":"not opened");failed+=!ok;}
    crypto_wipe(secret->data(),secret->size());return failed?1:0;
}
}
