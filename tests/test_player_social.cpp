#include "../tools/player_social.hpp"
#include "test.hpp"
#include <cstdlib>
int main(int argc, char **argv) {
  CHECK(argc == 3);
  if (argc != 3)
    return 2;
  setenv("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1], 1);
  auto wait = [](auto fn) {
    for (int i = 0; i < 300; ++i) {
      if (fn())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  };
  tools::VoiceAccount account(argv[2], "0.2.2");
  tools::PlayerSocial social(account);
  account.login("CasePlayer", "Ab12");
  CHECK(wait([&] { return !account.access_token().empty(); }));
  CHECK(wait([&] {
    return social.snapshot()["profile"]["username"].as_string() == "CasePlayer";
  }));
  social.context(0x1234567890abcdef, 0, {});
  CHECK(wait([&] { return social.ticket() == std::string(43, 'A'); }));
  std::array<std::string, 4> tickets{
      std::string(43, 'A'), std::string(43, 'B'), {}, {}};
  social.context(0x1234567890abcdef, 0, tickets, true);
  CHECK(wait([&] { return social.name(1) == "AllowedFriend"; }));
  CHECK(social.name(2).empty());
  social.context(0x1111111111111111, 0, {});
  CHECK(social.name(1).empty());
  account.clear();
  CHECK(wait([&] { return account.access_token().empty(); }));
  CHECK(wait([&] {
    return social.ticket().empty() &&
           social.snapshot()["profile"]["username"].as_string().empty();
  }));
  return test::failures() ? 1 : 0;
}
