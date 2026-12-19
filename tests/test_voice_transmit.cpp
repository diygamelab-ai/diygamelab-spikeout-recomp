#include "test.hpp"
#include "voice_transmit.hpp"
#include <cmath>

int main() {
    tools::VoiceShortcut shortcut;
    CHECK(!shortcut.update(true, false, false, 1));
    CHECK(shortcut.update(true, true, false, 1));
    CHECK(shortcut.update(true, true, false, 1));
    CHECK(!shortcut.update(true, false, false, 1));
    CHECK(!shortcut.update(true, false, true, 1));
    CHECK(!shortcut.update(true, true, true, 1));
    CHECK(!shortcut.update(true, true, true, 1)); // held/repeated polling never toggles
    CHECK(shortcut.update(true, false, true, 1)); // complete click enables
    CHECK(shortcut.update(true, false, true, 1));
    CHECK(shortcut.update(true, true, true, 1));
    CHECK(!shortcut.update(true, false, true, 1)); // second click disables
    CHECK(!shortcut.update(true, true, true, 1));
    CHECK(shortcut.update(true, false, true, 1));
    CHECK(!shortcut.update(false, true, true, 1)); // text entry/focus/disabled context
    CHECK(!shortcut.update(true, true, true, 1));
    CHECK(!shortcut.update(true, false, true, 1)); // releasing an unsafe press cannot re-arm
    CHECK(!shortcut.update(true, true, true, 1));
    CHECK(shortcut.update(true, false, true, 1));
    CHECK(!shortcut.update(true, false, true, 2)); // new room resets latch
    CHECK(!shortcut.update(true, true, true, 2));
    CHECK(shortcut.update(true, false, true, 2));
    CHECK(!shortcut.update(true, true, false, 2)); // mode change while held requires release
    CHECK(!shortcut.update(true, false, false, 2));
    CHECK(shortcut.update(true, true, false, 2));

    // Menu is the same gameplay boundary as other buttons. Only a held input
    // that is still present on return is read, and the room may not send in menu.
    tools::VoiceShortcut menu_shortcut;
    CHECK(!menu_shortcut.update(true, false, false, 1));
    CHECK(!menu_shortcut.update(true, true, false, 1, true));
    CHECK(menu_shortcut.update(true, true, false, 1));
    CHECK(!menu_shortcut.update(true, true, false, 1, true));
    CHECK(!menu_shortcut.update(true, false, false, 1, true));
    CHECK(!menu_shortcut.update(true, false, false, 1));

    CHECK(!menu_shortcut.update(true, false, true, 1));
    CHECK(!menu_shortcut.update(true, true, true, 1, true));
    CHECK(!menu_shortcut.update(true, true, true, 1));
    CHECK(menu_shortcut.update(true, false, true, 1));
    CHECK(!menu_shortcut.update(true, true, true, 1, true));
    CHECK(!menu_shortcut.update(true, false, true, 1, true));
    CHECK(!menu_shortcut.update(true, false, true, 1));
    CHECK(!menu_shortcut.update(true, true, false, 1, true));
    CHECK(!menu_shortcut.update(true, true, false, 2)); // room change still needs release
    CHECK(!menu_shortcut.update(true, false, false, 2));
    CHECK(menu_shortcut.update(true, true, false, 2));
    CHECK(!menu_shortcut.update(true, true, false, 2, true));
    CHECK(!menu_shortcut.update(false, false, false, 2, true)); // focus or voice access lost
    CHECK(!menu_shortcut.update(true, false, false, 2, true));
    CHECK(!menu_shortcut.update(true, true, false, 2));
    CHECK(!menu_shortcut.update(true, false, false, 2));
    CHECK(menu_shortcut.update(true, true, false, 2));

    tools::VoiceShortcut focus_before_menu;
    CHECK(!focus_before_menu.update(true, false, false, 1));
    CHECK(!focus_before_menu.update(false, false, false, 1));
    CHECK(!focus_before_menu.update(true, true, false, 1));
    for (int i = 0; i < 2; ++i) {
        CHECK(!focus_before_menu.update(true, false, false, 1, true));
        CHECK(!focus_before_menu.update(true, true, false, 1));
    }
    CHECK(!focus_before_menu.update(true, false, false, 1));
    CHECK(focus_before_menu.update(true, true, false, 1));

    // A neutral/pairing gate is not a physical release. Closing the menu
    // with Jump and PTT held must not release PTT's existing focus block.
    CHECK(!focus_before_menu.update(false, std::nullopt, false, 1));
    CHECK(!focus_before_menu.update(true, true, false, 1));
    CHECK(!focus_before_menu.update(true, std::nullopt, false, 1, true));
    CHECK(!focus_before_menu.update(true, std::nullopt, false, 1));
    CHECK(!focus_before_menu.update(true, true, false, 1));
    CHECK(!focus_before_menu.update(true, false, false, 1));
    CHECK(focus_before_menu.update(true, true, false, 1));
    CHECK(!focus_before_menu.update(true, true, false, 1, false, true)); // loss + gain in one event batch
    CHECK(!focus_before_menu.update(true, true, false, 1));
    CHECK(!focus_before_menu.update(true, false, false, 1));
    CHECK(focus_before_menu.update(true, true, false, 1));

    tools::VoiceShortcut unplugged;
    CHECK(!unplugged.update(true, false, true, 1));
    CHECK(!unplugged.update(true, true, true, 1));
    CHECK(!unplugged.update(true, std::nullopt, true, 1, false, true));
    CHECK(!unplugged.update(true, true, true, 1, false, true));
    CHECK(!unplugged.update(true, false, true, 1));
    CHECK(!unplugged.update(true, true, true, 1));
    CHECK(unplugged.update(true, false, true, 1));
    CHECK(!unplugged.update(true, std::nullopt, true, 1, false, true));

    tools::VoiceTransmission transmitter;
    tools::VoiceTransmission::Frame silence{};
    std::vector<tools::VoiceTransmission::Packet> sent;
    const auto send = [&](const auto& packet) { sent.push_back(packet); };
    for (int i = 0; i < 150; ++i) CHECK(transmitter.process(silence, send));
    CHECK(sent.empty()); // three seconds of initial silence produce no network audio
    tools::VoiceTransmission::Frame speech{};
    for (std::size_t i = 0; i < speech.size(); ++i)
        speech[i] = static_cast<int16_t>(6000 * std::sin(2 * 3.141592653589793 * 180 * static_cast<double>(i) / 48000));
    CHECK(transmitter.process(speech, send));
    CHECK(transmitter.speech());
    CHECK_EQ(sent.size(), std::size_t(6)); // 100ms lead-in plus current speech frame
    CHECK(sent.front().pcm == silence);
    CHECK(sent.back().pcm == speech);
    for (int i = 0; i < 30; ++i) CHECK(transmitter.process(speech, send));
    const auto talking = sent.size();
    for (int i = 0; i < 150; ++i) CHECK(transmitter.process(silence, send));
    CHECK_EQ(sent.size(), talking + 15); // exactly 300ms tail, then no more packets
    const auto quiet = sent.size();
    for (int i = 0; i < 50; ++i) CHECK(transmitter.process(silence, send));
    CHECK_EQ(sent.size(), quiet);
    // Every gated Opus packet remains decodable after skipped silence.
    auto* decoder = opus_decoder_create(48000, 1, nullptr);
    CHECK(decoder != nullptr);
    if (decoder) {
        tools::VoiceTransmission::Frame decoded;
        for (const auto& packet : sent)
            CHECK_EQ(opus_decode(decoder, packet.encoded.data(), static_cast<opus_int32>(packet.encoded.size()), decoded.data(), 960, 0), 960);
        opus_decoder_destroy(decoder);
    }
    transmitter.reset();
    sent.clear();
    CHECK(transmitter.process(speech, send));
    CHECK_EQ(sent.size(), std::size_t(1)); // no pre-roll retained across PTT off/room changes
    return test::failures() == 0 ? 0 : 1;
}
