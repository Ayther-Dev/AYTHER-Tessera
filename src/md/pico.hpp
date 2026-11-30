#pragma once

#include "md/state_io.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::md {

/// NEC uPD7759 ADPCM speech/SFX synthesizer + Sega Pico tablet/page I/O
/// ($800000-$80001F) (spec 008, TP-602.1).
class Pico {
public:
  static constexpr std::uint8_t kMaxPage = 6;

  void init(std::span<const std::uint8_t> rom, std::uint8_t hw_version = 0x20);
  void reset();

  [[nodiscard]] bool present() const noexcept { return present_; }

  // Tablet pen coordinates (X: 0..380, Y: 0..239), pen_down, and book page
  // 0..6.
  void set_pen(std::uint16_t x, std::uint16_t y, bool pen_down) noexcept;
  void set_page(std::uint8_t page) noexcept;
  void set_buttons(std::uint8_t dpad_and_red) noexcept;

  [[nodiscard]] std::uint16_t pen_x() const noexcept { return pen_x_; }
  [[nodiscard]] std::uint16_t pen_y() const noexcept { return pen_y_; }
  [[nodiscard]] bool pen_down() const noexcept { return pen_down_; }
  [[nodiscard]] std::uint8_t page() const noexcept { return page_; }

  // 68000 bus interface for $800000-$80001F.
  [[nodiscard]] static bool handles_addr(std::uint32_t address) noexcept {
    const std::uint32_t a = address & 0xFFFFFFU;
    return a >= 0x800000U && a <= 0x80001FU;
  }
  [[nodiscard]] std::uint8_t read8(std::uint32_t address) const noexcept;
  void write8(std::uint32_t address, std::uint8_t value) noexcept;

  /// Generates `frame_samples` stereo S16 samples from the uPD7759 ADPCM
  /// decoder and mixes them into `out_stereo`.
  void mix_adpcm(std::span<std::int16_t> out_stereo,
                 std::uint32_t out_rate_hz = 48000);

  void save(StateWriter &w) const;
  void load(StateReader &r);

private:
  void adpcm_step_nibble(std::uint8_t nibble) noexcept;

  bool present_{false};
  std::span<const std::uint8_t> rom_;
  std::uint8_t hw_version_{0x20};

  // Tablet & page state
  std::uint16_t pen_x_{0x0080};
  std::uint16_t pen_y_{0x0080};
  bool pen_down_{false};
  std::uint8_t buttons_{0xFF}; // active-low
  std::uint8_t page_{0};

  // NEC uPD7759 ADPCM state
  std::array<std::uint8_t, 64> fifo_{};
  std::uint8_t fifo_head_{0};
  std::uint8_t fifo_tail_{0};
  std::uint8_t fifo_count_{0};
  bool adpcm_playing_{false};
  std::int32_t adpcm_sample_{0};
  std::uint8_t adpcm_step_idx_{0};
  std::uint32_t adpcm_accum_{0};
  bool high_nibble_{false};
  std::uint8_t current_byte_{0};
};

/// Returns true if the plain Mega Drive ROM header identifies Sega Pico.
[[nodiscard]] bool is_pico_rom(std::span<const std::uint8_t> rom) noexcept;

} // namespace tessera::md
