#pragma once

#include "mcd/disc_image.hpp"
#include "mcd/gate_array.hpp"
#include "md/state_io.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::mcd {

class CdgDecoder {
public:
  static constexpr std::uint32_t kWidth = 300;
  static constexpr std::uint32_t kHeight = 216;
  static constexpr std::uint32_t kTileW = 6;
  static constexpr std::uint32_t kTileH = 12;

  void reset();

  /// Feeds a 96-byte R-W subchannel block (4 packets of 24 bytes).
  void feed_subchannel(std::span<const std::uint8_t, 96> rw);

  /// Feeds a single 24-byte CD+G packet.
  void feed_packet(std::span<const std::uint8_t, 24> pkt);

  /// Renders the 300x216 RGBA8 framebuffer into `out_rgba`.
  void render_rgba(std::span<std::uint8_t> out_rgba) const;

  [[nodiscard]] const std::array<std::uint32_t, 16> &palette() const noexcept {
    return palette_;
  }
  [[nodiscard]] std::uint8_t pixel(std::uint32_t x,
                                   std::uint32_t y) const noexcept {
    if (x >= kWidth || y >= kHeight)
      return 0;
    return screen_[static_cast<std::size_t>(y) * kWidth + x];
  }

  void save(md::StateWriter &w) const;
  void load(md::StateReader &r);

private:
  std::array<std::uint8_t, kWidth * kHeight> screen_{};
  std::array<std::uint32_t, 16>
      palette_{}; // RGBA8 packed (A<<24 | B<<16 | G<<8 | R)
  std::uint8_t border_color_{0};
  std::uint8_t transparent_color_{0};
  std::uint8_t h_offset_{0};
  std::uint8_t v_offset_{0};
};

class CdDrive {
public:
  enum class DriveStatus : std::uint8_t {
    Stopped = 0x00,
    Playing = 0x01,
    Seeking = 0x02,
    Paused = 0x04,
    NoDisc = 0x05,
    ReadingToc = 0x09,
  };

  static constexpr std::uint32_t kCdAudioRateHz = 44100;
  static constexpr std::uint32_t kSamplesPerSector = 588; // 2352 / 4

  void reset();
  void attach_disc(const DiscImage *disc);

  // Gate Array Sub-side CDD register interface ($FF8034..$FF804A).
  [[nodiscard]] std::uint16_t read_reg(std::uint32_t reg_off) const;
  void write_reg(std::uint32_t reg_off, std::uint16_t val, GateArray &ga);

  /// Advances CD drive by one video frame (75 sectors/sec; ~1.25 sectors @ 60
  /// Hz) and mixes CD-DA audio into `out_stereo` (48 kHz S16 interleaved).
  void step_frame(GateArray &ga, std::span<std::int16_t> out_stereo,
                  std::uint32_t out_rate_hz = 48000, bool pal = false);

  [[nodiscard]] DriveStatus status() const noexcept { return status_; }
  [[nodiscard]] std::uint32_t current_lba() const noexcept {
    return current_lba_;
  }
  [[nodiscard]] std::uint16_t fader() const noexcept { return reg_fader_; }
  [[nodiscard]] const CdgDecoder &cdg() const noexcept { return cdg_; }
  [[nodiscard]] CdgDecoder &cdg_mut() noexcept { return cdg_; }

  void save(md::StateWriter &w) const;
  void load(md::StateReader &r);

private:
  void execute_cdd_command(GateArray &ga);
  void update_status_playing();
  void read_current_sector_audio();

  const DiscImage *disc_{nullptr};
  DriveStatus status_{DriveStatus::NoDisc};
  std::uint32_t current_lba_{0};
  std::uint32_t sector_accum_{0};

  std::uint16_t reg_fader_{0x0400}; // 1024 = 100% volume
  std::uint16_t reg_ctrl_{0};
  std::array<std::uint16_t, 5> cdd_status_{};
  std::array<std::uint16_t, 5> cdd_cmd_{};

  std::array<std::int16_t, kSamplesPerSector * 2> cdda_sector_pcm_{};
  std::uint32_t cdda_pos_{kSamplesPerSector};
  std::uint32_t cdda_resample_accum_{0};
  bool current_sector_is_audio_{false};

  CdgDecoder cdg_;
};

} // namespace tessera::mcd
