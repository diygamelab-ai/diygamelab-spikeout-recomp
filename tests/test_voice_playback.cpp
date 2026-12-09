#include "test.hpp"
#include "voice_playback.hpp"
int main() {
    using Playback = tools::VoicePlayback;
    CHECK_EQ(Playback::display(250), 100);
    CHECK_EQ(Playback::display(500), 200);
    CHECK_EQ(Playback::actual(100), 250);
    CHECK_EQ(Playback::actual(200), 500);
    CHECK_EQ(Playback::step(250, 1), 275);
    CHECK_EQ(Playback::step(250, -1), 225);
    CHECK_EQ(Playback::step(0, -1), 0);
    CHECK_EQ(Playback::step(500, 1), 500);
    CHECK_EQ(Playback::volume(1000), 500); // old settings respect the new ceiling
    Playback mixer;
    Playback::Frame pcm{}; pcm.fill(1000);
    CHECK(!mixer.pull(100));
    mixer.push(0, pcm);
    CHECK_EQ(mixer.pull(100)->back(), 1000); // unity removes the old 80% attenuation
    mixer.push(0, pcm); mixer.pull(500); // settle the volume-change ramp
    mixer.push(0, pcm);
    CHECK_EQ(mixer.pull(500)->front(), 5000);
    mixer.reset(); mixer.push(0, pcm);
    CHECK_EQ(mixer.pull(Playback::actual(100))->back(), 2500); // displayed default is actually 2.5x
    mixer.push(0, pcm); mixer.pull(Playback::actual(200));
    mixer.push(0, pcm);
    CHECK_EQ(mixer.pull(Playback::actual(200))->front(), 5000); // displayed max is actually 5x
    mixer.push(0, pcm);
    const auto muted = mixer.pull(0);
    for (auto sample : *muted) CHECK_EQ(sample, 0);
    mixer.reset();
    pcm.fill(2000);
    for (std::size_t seat = 0; seat < 3; ++seat) mixer.push(seat, pcm);
    CHECK_EQ(mixer.pull(100)->front(), 6000); // concurrent voices are added, not averaged or ducked
    pcm.fill(32767);
    for (std::size_t seat = 0; seat < 3; ++seat) mixer.push(seat, pcm);
    const auto loud = mixer.pull(1000);
    for (auto sample : *loud) CHECK(sample > 0 && sample < 32000); // no wrap or hard rail clipping
    pcm.fill(-32768);
    for (std::size_t seat = 0; seat < 3; ++seat) mixer.push(seat, pcm);
    const auto negative = mixer.pull(1000);
    for (auto sample : *negative) CHECK(sample < 0 && sample > -32000);
    mixer.reset();
    pcm.fill(0); mixer.push(0, pcm);
    const auto quiet = mixer.pull(1000);
    for (auto sample : *quiet) CHECK_EQ(sample, 0);
    // A departed peer's queued audio must not leak into future mixes.
    pcm.fill(1000); mixer.push(1, pcm); mixer.clear(1); CHECK(mixer.empty());
    return test::failures() == 0 ? 0 : 1;
}
