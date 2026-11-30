#pragma once

#include "md/audio_events.hpp"
#include "md/state_io.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::mcd {

class Rf5c164 {
public:
  static constexpr std::size_t kWaveRamSize = 65536; // 64 KiB
  static constexpr std::size_t kChannels = 8;
  static constexpr std::uint32_t kChipRateHz = 32552; // 12.5 MHz / 384

  struct Channel {
    std::uint8_t env{0};
    std::uint8_t pan{0xFF};
    std::uint16_t fd{0};
    std::uint16_t ls{0};
    std::uint8_t st{0};
    std::uint32_t addr{0}; // 16.11 fixed-point into 64 KiB Wave RAM
    bool active{false};
  };

  Rf5c164();

  void reset();

  [[nodiscard]] std::uint8_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint8_t val,
             std::uint64_t t_global = 0, std::uint32_t t_frame = 0,
             std::uint32_t t_cycles = 0);

  /// Sets the 18-bit AUDIO_MUTE mask; bits 10..17 mute PCM channels 0..7.
  /// Never included in savestate (RF-3.9 / RF-8.1).
  void set_mute_mask(std::uint32_t mask18) noexcept { mute_mask_ = mask18; }
  [[nodiscard]] std::uint32_t mute_mask() const noexcept { return mute_mask_; }

  /// Generates `frame_samples` interleaved S16 stereo samples at `out_rate_hz`
  /// (typically 48000 Hz) and mixes/writes them into `out_stereo`.
  void render_stereo(std::span<std::int16_t> out_stereo,
                     std::uint32_t out_rate_hz = 48000);

  /// Drains pending PCM observation events (schema 2).
  [[nodiscard]] std::vector<md::AudioEvent> take_events();

  [[nodiscard]] const Channel &channel(std::size_t idx) const noexcept {
    return channels_[idx & 7U];
  }
  [[nodiscard]] std::span<const std::uint8_t> wave_ram() const noexcept {
    return wave_ram_;
  }
  [[nodiscard]] std::span<std::uint8_t> wave_ram_mut() noexcept {
    return wave_ram_;
  }

  void save(md::StateWriter &w) const;
  void load(md::StateReader &r);

private:
  void emit_event(md::AudioEventType type, std::uint8_t ch, std::uint32_t reg,
                  std::uint32_t data, std::uint64_t t_global,
                  std::uint32_t t_frame, std::uint32_t t_cycles);
  void step_one_chip_sample(std::int32_t &out_l, std::int32_t &out_r);

  std::vector<std::uint8_t> wave_ram_;
  std::array<Channel, kChannels> channels_{};
  std::uint8_t ctrl_{0};
  std::uint8_t chan_on_off_{0xFF}; // active-low: 1 = off
  std::uint32_t mute_mask_{0};
  std::uint32_t resample_accum_{0};
  std::int32_t last_l_{0};
  std::int32_t last_r_{0};
  std::vector<md::AudioEvent> events_;
};

} // namespace tessera::mcd
