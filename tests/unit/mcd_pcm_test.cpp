#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "mcd/rf5c164.hpp"
#include "md/state_io.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace {

void write_pcm_reg(tessera::mcd::Rf5c164 &pcm, std::uint32_t reg_idx,
                   std::uint8_t val, std::uint64_t tg = 0, std::uint32_t tf = 0,
                   std::uint32_t tc = 0) {
  pcm.write(reg_idx * 2 + 1, val, tg, tf, tc);
}

} // namespace

TEST_CASE(
    "RF5C164 renders all 8 channels, loops on 0xFF and emits schema-2 events") {
  tessera::mcd::Rf5c164 pcm;

  // Write a positive PCM sample (0xC0 -> sign=1, mag=0x40) in bank 0
  // ($0000..$00FF) and loop terminator 0xFF at $0100.
  write_pcm_reg(pcm, 7, 0x80); // EN=1, MOD=0, bank 0
  for (std::uint32_t i = 0; i < 64; ++i) {
    pcm.write(0x2000 + i * 2 + 1, 0xC0);
  }
  pcm.write(0x2000 + 64 * 2 + 1, 0xFF);

  // Configure all 8 channels with ST=0, LS=0, FD=0x0800 (1.0x), ENV=0x80,
  // PAN=0xFF.
  for (std::uint8_t ch = 0; ch < 8; ++ch) {
    write_pcm_reg(pcm, 7, static_cast<std::uint8_t>(0xC0U | ch));
    write_pcm_reg(pcm, 0, 0x80); // ENV
    write_pcm_reg(pcm, 1, 0xFF); // PAN
    write_pcm_reg(pcm, 2, 0x00); // FDL
    write_pcm_reg(pcm, 3, 0x08); // FDH (0x0800)
    write_pcm_reg(pcm, 4, 0x00); // LSL
    write_pcm_reg(pcm, 5, 0x00); // LSH
    write_pcm_reg(pcm, 6, 0x00); // ST
  }

  // Enable all 8 channels (active-low 0x00).
  write_pcm_reg(pcm, 8, 0x00, 1000, 1, 100);

  const auto events = pcm.take_events();
  REQUIRE(events.size() == 8);
  for (std::uint8_t ch = 0; ch < 8; ++ch) {
    CHECK(events[ch].source ==
          static_cast<std::uint8_t>(tessera::md::AudioSource::pcm));
    CHECK(events[ch].type ==
          static_cast<std::uint8_t>(tessera::md::AudioEventType::note_on));
    CHECK(events[ch].channel == ch);
    CHECK(events[ch].schema == tessera::md::kAudioEventSchema);
    CHECK(events[ch].data == 0xFF800800U);
  }

  std::vector<std::int16_t> out(800 * 2, 0);
  pcm.render_stereo(out, 48000);
  const bool has_signal = std::any_of(out.begin(), out.end(),
                                      [](std::int16_t s) { return s != 0; });
  CHECK(has_signal);

  // Disable channel 0 -> NOTE_OFF emitted.
  write_pcm_reg(pcm, 8, 0x01, 2000, 2, 200);
  const auto off_events = pcm.take_events();
  REQUIRE(off_events.size() == 1);
  CHECK(off_events[0].type ==
        static_cast<std::uint8_t>(tessera::md::AudioEventType::note_off));
  CHECK(off_events[0].channel == 0);
}

TEST_CASE(
    "RF5C164 AUDIO_MUTE bits 10..17 silence only mix without altering state") {
  auto run_pcm = [](std::uint32_t mute_mask) {
    tessera::mcd::Rf5c164 pcm;
    write_pcm_reg(pcm, 7, 0x80);
    for (std::uint32_t i = 0; i < 128; ++i) {
      pcm.write(0x2000 + i * 2 + 1, 0xC0);
    }
    write_pcm_reg(pcm, 7, 0xC3); // Select channel 3
    write_pcm_reg(pcm, 0, 0xFF);
    write_pcm_reg(pcm, 1, 0xFF);
    write_pcm_reg(pcm, 3, 0x08);
    write_pcm_reg(pcm, 8, static_cast<std::uint8_t>(~(1U << 3)));

    pcm.set_mute_mask(mute_mask);
    std::vector<std::int16_t> out(400 * 2, 0);
    pcm.render_stereo(out, 48000);

    std::vector<std::uint8_t> state;
    tessera::md::StateWriter w(state);
    pcm.save(w);
    return std::pair{out, state};
  };

  const auto [unmuted_audio, unmuted_state] = run_pcm(0);
  // Bit 10 + 3 = bit 13 mutes PCM channel 3.
  const auto [muted_audio, muted_state] = run_pcm(1U << 13);

  CHECK(unmuted_state == muted_state);
  CHECK(std::any_of(unmuted_audio.begin(), unmuted_audio.end(),
                    [](std::int16_t s) { return s != 0; }));
  CHECK(std::all_of(muted_audio.begin(), muted_audio.end(),
                    [](std::int16_t s) { return s == 0; }));
}
