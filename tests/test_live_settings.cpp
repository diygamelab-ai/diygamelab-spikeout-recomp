#include "live_settings.hpp"
#include "test.hpp"

#include <chrono>
#include <iterator>

int main() {
    namespace fs = std::filesystem;
    using namespace tools;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto folder = fs::temp_directory_path() / ("spikeout-live-settings-" + std::to_string(stamp));
    if (!fs::create_directory(folder)) return 2;
    const auto file = folder / "youtube-live.ini";
    const auto bytes = [](const fs::path& path) {
        std::ifstream input(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
    };
    const auto write = [&](const std::string& text) {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
    };

    auto settings = LiveSettings::read(file);
    CHECK(!fs::exists(file));
    CHECK(!settings.needs_reentry);
    CHECK_EQ(settings.quality, LiveQuality::p720);
    settings.url = "rtmps://example.test/live";
    settings.key = "test_key";
    settings.watch_url = "https://example.test/watch";
    for (std::size_t q = 0; q < kLiveQualities.size(); ++q) {
        settings.quality = static_cast<LiveQuality>(q);
        CHECK(settings.save(file));
        CHECK(bytes(file).starts_with("stream_url = rtmps://example.test/live\n"));
        CHECK(bytes(file).find(std::string("stream_quality = ") + kLiveQualities[q] + "\n") != std::string::npos);
        CHECK_EQ(LiveSettings::read(file).quality, settings.quality);
    }
    settings.wide = true;
    settings.joystick = false;
    settings.mix = {false, true, true, 175, 35, LiveMusic::custom};
    settings.music_file = "/music/stream background.mp3";
    CHECK(settings.save(file));
    CHECK(settings.clear_watching_link(file));
    const auto stopped = LiveSettings::read(file);
    CHECK(stopped.watch_url.empty());
    CHECK(bytes(file).find("watch_url = \n") != std::string::npos);
    CHECK_EQ(stopped.url, settings.url);
    CHECK_EQ(stopped.key, settings.key);
    CHECK_EQ(stopped.quality, LiveQuality::p2160);

    CHECK(stopped.wide && !stopped.joystick);
    CHECK(stopped.mix == settings.mix);
    CHECK_EQ(stopped.music_file, settings.music_file);

    auto invalid = settings;
    invalid.url = "rtmps://?missing-host";
    CHECK(!invalid.valid_url() && invalid.valid_key() && invalid.destination().empty());
    invalid.url = settings.url;
    invalid.key = "invalid key";
    CHECK(invalid.valid_url() && !invalid.valid_key() && invalid.destination().empty());

    const std::string encrypted = "DIYGLIVE1\nfixture ciphertext";
    write(encrypted);
    auto legacy = LiveSettings::read(file);
    CHECK(legacy.needs_reentry);
    CHECK(legacy.key.empty());
    CHECK_EQ(bytes(file), encrypted);
    legacy.key = "new_test_key";
    CHECK(legacy.save(file));
    CHECK(!legacy.needs_reentry);
    CHECK_EQ(bytes(folder / "youtube-live.ini.encrypted-backup"), encrypted);
    CHECK_EQ(LiveSettings::read(file).key, legacy.key);

    write("stream_quality = 1440p\nstream_key = old_style_key\n");
    auto plain = LiveSettings::read(file);
    CHECK_EQ(plain.quality, LiveQuality::p1440);
    CHECK_EQ(plain.key, std::string("old_style_key"));
    CHECK(plain.mix == LiveMix{});
    CHECK(plain.joystick && !plain.wide);
    const auto original = bytes(file);
    plain.watch_url = "broken\nsecond line";
    CHECK(!plain.save(file));
    CHECK_EQ(bytes(file), original);

    fs::remove_all(folder);
    return test::failures() ? 1 : 0;
}
