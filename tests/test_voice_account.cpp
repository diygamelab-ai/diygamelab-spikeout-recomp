#include "test.hpp"
#include "../tools/voice_account.hpp"

template <class F> bool wait_for(F ready) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!ready()) {
        if (std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}
int main(int argc, char** argv) {
    if (argc != 3) return 2;
#ifdef _WIN32
    _putenv_s("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1]);
#else
    setenv("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1], 1);
#endif
    const auto file = std::filesystem::path(argv[2]);
    {
        tools::VoiceAccount account(file, "test", std::chrono::milliseconds(50));
        account.login("CasePlayer", "Ab12");
        CHECK(wait_for([&] { return !account.access_token().empty() && std::filesystem::exists(file); }));
        CHECK_EQ(account.display(), std::string("CasePlayer (voice)"));
        std::ifstream in(file); const std::string text((std::istreambuf_iterator<char>(in)), {});
        CHECK(text.find("device_token=d_") != text.npos);
        CHECK(text.find("Ab12") == text.npos);
        CHECK(text.find("launch") == text.npos);
#ifndef _WIN32
        CHECK((std::filesystem::status(file).permissions() & std::filesystem::perms::group_read) == std::filesystem::perms::none);
#endif
    } // Closing a game must not sign out its saved device.
    {
        tools::VoiceAccount account(file, "test", std::chrono::milliseconds(50));
        CHECK(wait_for([&] { return account.has_valid_session(); }));
        account.set_room(std::string(24, 'r'), "initial-grant");
        std::optional<net::voice_service::Result> update;
        CHECK(wait_for([&] { update = account.take_voice(std::string(24, 'r')); return update.has_value(); }));
        CHECK(update && update->ok() && !update->turn_servers.empty());
        // Telemetry failures do not invalidate login or voice; no repeated voice request while credential is valid.
        std::this_thread::sleep_for(std::chrono::milliseconds(180));
        CHECK(account.has_valid_session());
        CHECK(!account.take_voice(std::string(24,'r')));
        const auto reset_begin=std::chrono::steady_clock::now();
        account.reset_voice();
        CHECK(std::chrono::steady_clock::now()-reset_begin<std::chrono::milliseconds(100)); // HTTP never runs on caller/game thread
        // Explicit reset renews room authorization and then obtains a new credential directly from the edge.
        CHECK(wait_for([&] {
            update = account.take_voice(std::string(24, 'r'));
            return update && update->credential_id == "renewed-credential";
        }));
        CHECK(update && update->ok() && !update->turn_servers.empty());
        CHECK(wait_for([&] { return !account.has_valid_session(); }));
        CHECK(!account.access_token().empty());
        account.clear_room(std::string(24, 'r'));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        account.clear();
        CHECK(wait_for([&] { return !account.busy && !std::filesystem::exists(file); }));
        CHECK(!account.has_valid_session());
    }
    {
        tools::VoiceAccount account(file, "test", std::chrono::milliseconds(50));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK(!account.has_valid_session());
    }
    return test::failures() == 0 ? 0 : 1;
}
