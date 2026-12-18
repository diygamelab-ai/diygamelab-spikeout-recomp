#pragma once

#include "net/random_bytes.hpp"
#include "net/voice_service.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tools {

// One run gets a fresh ID. Only the durable device credential is saved in the INI.
class VoiceAccount {
public:
    std::atomic<bool> busy{false}, signing_out{false}, changed{false};
    static std::string platform() {
#ifdef _WIN32
        return "windows";
#elif defined(__APPLE__)
        return "macos";
#elif defined(__linux__)
        return "linux";
#else
        return "other";
#endif
    }
    VoiceAccount(std::filesystem::path file, std::string version,
                 std::chrono::milliseconds interval = std::chrono::seconds(300))
        : file_(std::move(file)), version_(std::move(version)), interval_(interval) {
        std::array<uint8_t, 24> random{};
        if (!net::random_bytes(random.data(), random.size())) { status_ = "Secure random unavailable"; return; }
        for (auto byte : random) { launch_ += "0123456789abcdef"[byte >> 4]; launch_ += "0123456789abcdef"[byte & 15]; }
        worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }
    ~VoiceAccount() {
        if (worker_.joinable()) { worker_.request_stop(); wake_.notify_all(); worker_.join(); }
    }
    void login(const std::string& name, std::string password) {
        std::lock_guard guard(lock_);
        if (!token_.empty() || busy || launch_.empty()) return;
        busy = true; changed = true; name_command_ = name; password_command_ = std::move(password);
        wake_.notify_all();
    }
    void reset_voice() {
        std::lock_guard guard(lock_);
        if (busy || token_.empty()) return;
        reset_command_ = true; busy = true; status_ = "Resetting voice access..."; changed = true;
        wake_.notify_all();
    }
    void clear() {
        std::lock_guard guard(lock_);
        if (busy || (token_.empty() && device_.empty())) return;
        token_.clear(); username_.clear(); room_.clear(); room_grant_.clear(); update_.reset();
        logout_command_ = true; busy = true; signing_out = true; changed = true; wake_.notify_all();
    }
    std::string access_token() const { std::lock_guard guard(lock_); return token_; }
    bool has_valid_session() const {
        std::lock_guard guard(lock_);
        return !token_.empty() && !session_rejected_;
    }
    struct SignIn { std::string name, token; bool ready; };
    SignIn sign_in() const { std::lock_guard guard(lock_); return {username_, token_, initial_ready_}; }
    void retry_restore() {
        std::lock_guard guard(lock_);
        if (!device_.empty() && token_.empty()) {
            retry_restore_ = true;
            busy = true;
            wake_.notify_all();
        }
    }
    std::string display() const {
        return display([](std::string_view text) { return std::string(text); });
    }
    template <typename Translate>
    std::string display(Translate translate) const {
        std::lock_guard guard(lock_);
        if (busy) return translate(signing_out ? "Signing out..." : "Signing in...");
        if (!token_.empty()) {
            if (status_.empty()) return username_ + translate(" (voice)");
            return username_ + translate(" (voice; ") + translate(status_) + ")";
        }
        return translate(status_.empty() ? "Sign in for voice" : std::string_view(status_));
    }
    void set_room(const std::string& room, const std::string& grant = {}) {
        std::lock_guard guard(lock_);
        if (room_ == room && room_grant_ == grant) return;
        room_ = room; room_grant_ = grant; room_changed_ = true; update_.reset(); wake_.notify_all();
    }
    void clear_room(const std::string& room) {
        std::lock_guard guard(lock_);
        if (room_ != room) return;
        room_.clear(); room_grant_.clear(); room_changed_ = true; update_.reset(); wake_.notify_all();
    }
    std::optional<net::voice_service::Result> take_voice(const std::string& room) {
        std::lock_guard guard(lock_);
        if (room != room_) return {};
        return std::exchange(update_, {});
    }
private:
    using Clock = std::chrono::steady_clock;
    std::filesystem::path file_;
    bool session_rejected_ = false;
    std::string version_, launch_;
    std::chrono::milliseconds interval_;
    mutable std::mutex lock_;
    std::condition_variable_any wake_;
    bool initial_ready_ = false, retry_restore_ = false;
    std::string username_, token_, device_, status_, room_, room_grant_, name_command_, password_command_;
    bool logout_command_ = false, room_changed_ = false, reset_command_ = false;
    std::optional<net::voice_service::Result> update_;
    std::jthread worker_;

    bool save(const std::string& username, const std::string& device, bool pending_logout = false) {
        try {
            if (device.empty()) { std::filesystem::remove(file_); return true; }
            auto temporary = file_; temporary += "." + launch_ + ".tmp";
            { std::ofstream create(temporary, std::ios::binary | std::ios::trunc); if (!create) return false; }
#ifndef _WIN32
            std::filesystem::permissions(temporary, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
#endif
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                out << "[voice]\nusername=" << username << "\ndevice_token=" << device
                    << "\npending_logout=" << (pending_logout ? "1" : "0") << "\n";
                out.flush(); if (!out) { std::filesystem::remove(temporary); return false; }
            }
#ifdef _WIN32
            if (!MoveFileExW(temporary.c_str(), file_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::filesystem::remove(temporary); return false;
            }
#else
            std::filesystem::rename(temporary, file_);
#endif
            return true;
        } catch (...) { return false; }
    }
    void load() {
        std::ifstream in(file_, std::ios::binary);
        std::array<char, 4097> buffer{}; in.read(buffer.data(), buffer.size());
        if (in.gcount() >= static_cast<std::streamsize>(buffer.size())) return;
        std::string rest(buffer.data(), static_cast<std::size_t>(in.gcount()));
        while (!rest.empty()) {
            const auto end = rest.find('\n'); auto line = rest.substr(0, end);
            rest = end == rest.npos ? "" : rest.substr(end + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.starts_with("username=")) username_ = line.substr(9);
            if (line.starts_with("device_token=")) device_ = line.substr(13);
            if (line == "pending_logout=1") logout_command_ = true;
        }
        if (device_.size() != 45 || !device_.starts_with("d_") ||
            device_.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != device_.npos) {
            device_.clear(); username_.clear(); logout_command_ = false;
        }
    }
    void run(std::stop_token stop) {
        { std::lock_guard guard(lock_); load(); initial_ready_ = true; busy = !device_.empty(); signing_out = logout_command_; changed = true; }
        const auto never = Clock::time_point::max();
        auto next_presence = Clock::now(), next_login = Clock::now(), next_voice = never;
        while (!stop.stop_requested()) {
            std::string name, password, device, token, room, grant;
            bool logout = false, reset = false, room_changed = false;
            {
                std::unique_lock guard(lock_);
                const auto due = std::min({next_presence,next_login,next_voice});
                wake_.wait_until(guard, stop, due, [&] { return logout_command_ || reset_command_ || !name_command_.empty() || room_changed_; });
                if (std::exchange(retry_restore_, false)) next_login = Clock::now();
                if (stop.stop_requested()) break;
                name=std::exchange(name_command_,{}); password=std::exchange(password_command_,{});
                logout=logout_command_; reset=std::exchange(reset_command_,false);room_changed=std::exchange(room_changed_,false);
                device=device_;token=token_;room=room_;grant=room_grant_;
            }
            if (logout) {
                save("",device,true);
                const auto result=net::voice_service::device_logout(device);
                if(result.ok() || result.http_status==401){
                    save("","");std::lock_guard guard(lock_);device_.clear();logout_command_=false;
                    busy=false;signing_out=false;status_.clear();changed=true;
                }else{
                    std::unique_lock guard(lock_);wake_.wait_for(guard,stop,std::chrono::seconds(15),[]{return false;});
                }
                next_login=Clock::now();next_presence=Clock::now()+interval_;next_voice=never;continue;
            }
            const bool manual=!name.empty();
            if(manual || (token.empty()&&!device.empty()&&Clock::now()>=next_login)){
                auto result=manual?net::voice_service::game_login(name,password,launch_,version_,platform()):
                    net::voice_service::game_start(device,launch_,version_,platform());
                std::fill(password.begin(),password.end(),'\0');
                if(stop.stop_requested())break;
                if(result.ok()){
                    if(manual)device=result.device_token;
                    const bool saved=save(result.username,device);
                    std::lock_guard guard(lock_);device_=device;token_=result.token;session_rejected_=false;username_=result.username;
                    status_=saved?"":"Login could not be saved";busy=false;changed=true;
                    next_login=never;next_presence=Clock::now()+interval_;next_voice=room_.empty()?never:Clock::now();
                }else{
                    std::lock_guard guard(lock_);
                    if(!manual&&(result.http_status==401||result.http_status==403)){device_.clear();username_.clear();save("","");}
                    status_=result.error;busy=false;changed=true;next_login=Clock::now()+std::chrono::seconds(15);
                }
                continue;
            }
            if(token.empty()){
                next_presence=never;next_voice=never;
                if(device.empty())next_login=never;
                continue;
            }
            next_login=never;
            if(reset){
                auto result=net::voice_service::reset_voice(token);
                std::lock_guard guard(lock_);
                if(token_==token&&!logout_command_){
                    status_=result.error;busy=false;changed=true;
                    if(result.ok()){room_grant_.clear();grant.clear();next_voice=room_.empty()?never:Clock::now();}
                }
            }
            if(room_changed)next_voice=room.empty()?never:Clock::now();
            if(Clock::now()>=next_presence){
                // Telemetry failure must never change login, microphone, lease or credential state.
                const auto result = net::voice_service::presence(token);
                if (result.ok() || result.http_status == 401) {
                    std::lock_guard guard(lock_);
                    if (token_ == token) session_rejected_ = result.http_status == 401;
                }
                next_presence=Clock::now()+interval_;
            }
            if(!room.empty()&&Clock::now()>=next_voice){
                net::voice_service::Result result;
                if(grant.empty() || !room_changed){
                    result=net::voice_service::renew_room_grant(token,room);
                    grant=result.room_grant;
                }
                if(!grant.empty()){
                    result=net::voice_service::voice_credentials(grant);
                    if(result.http_status==401||result.http_status==403){
                        auto fresh=net::voice_service::renew_room_grant(token,room);
                        if(fresh.ok()&&!fresh.room_grant.empty()){grant=fresh.room_grant;result=net::voice_service::voice_credentials(grant);}
                        else result=fresh;
                    }
                }
                next_voice=never; // denied ownership is shown to the player; no polling or keypress HTTP loop
                if(result.ok()){
                    const auto now_ms=static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count());
                    const auto delay=result.expires_at_ms>now_ms+300000?result.expires_at_ms-now_ms-300000:30000;
                    next_voice=Clock::now()+std::chrono::milliseconds(delay);
                }
                std::lock_guard guard(lock_);
                if(token_==token&&room_==room&&!logout_command_){room_grant_=grant;update_=result;}
            }
        }
        std::string token;
        {std::lock_guard guard(lock_);token=token_;}
        if(!token.empty())net::voice_service::closed(token);
    }
};
} // namespace tools
