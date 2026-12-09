#include "test.hpp"
#include "net/voice_service.hpp"

// The Python fixture supplies a disposable loopback HTTP service, never a real account.
int main(int argc, char** argv) {
    if (argc != 2) return 2;
#ifdef _WIN32
    _putenv_s("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1]);
#else
    setenv("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1], 1);
#endif
    const auto signed_in = net::voice_service::login("CasePlayer", "Ab12");
    CHECK(signed_in.ok());
    CHECK_EQ(signed_in.username, std::string("CasePlayer"));
    CHECK_EQ(signed_in.token, std::string("test-session-token"));
    const auto wrong_password = net::voice_service::login("CasePlayer", "wrong");
    CHECK(!wrong_password.ok());
    CHECK_EQ(wrong_password.error, std::string("Invalid credentials"));
    CHECK(!net::voice_service::login("caseplayer", "Ab12").ok());
    CHECK_EQ(net::voice_service::login("InvalidJson", "Ab12").error, std::string("Invalid voice service response"));
    CHECK_EQ(net::voice_service::login("MissingToken", "Ab12").error, std::string("Invalid login response"));
    const auto edge = net::voice_service::game_login("CasePlayer", "Ab12", "test-launch", "test", "macos");
    CHECK(edge.ok());
    CHECK_EQ(edge.token, std::string("g_test"));
    const auto legacy = net::voice_service::game_login("LegacyBackend", "Ab12", "test-launch", "test", "macos");
    CHECK(!legacy.ok());
    CHECK_EQ(legacy.error, std::string("Update the voice backend for independent voice access"));
    const auto hosted = net::voice_service::create_room(signed_in.token, "1234567890abcdef", "ABC123", 0);
    CHECK(hosted.ok());
    CHECK_EQ(hosted.room_id, std::string("test-room"));
    CHECK_EQ(hosted.secret, std::string("test-room-secret"));
    CHECK_EQ(hosted.room_grant, std::string("test-room-grant"));
    const auto joined = net::voice_service::join_room(signed_in.token, "1234567890abcdef", hosted.secret, 3);
    CHECK(joined.ok());
    CHECK_EQ(joined.room_id, hosted.room_id);
    CHECK_EQ(joined.room_grant, hosted.room_grant);
    return test::failures() == 0 ? 0 : 1;
}
