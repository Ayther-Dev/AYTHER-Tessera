#include "md/pico.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::md {
namespace {

constexpr std::array<std::uint8_t, 7> kPageBitmasks = {
    0x00U, 0x01U, 0x03U, 0x07U, 0x0FU, 0x1FU, 0x3FU};

constexpr std::array<int, 16> kUpdStepAdjust = {-1, -1, 0, 0, 1, 2, 2, 3,
                                                -1, -1, 0, 0, 1, 2, 2, 3};

constexpr std::array<int, 16> kUpdStepSize = {16, 17, 19, 21, 23, 25, 28, 31,
                                              34, 37, 41, 45, 50, 55, 60, 66};

} // namespace

bool is_pico_rom(std::span<const std::uint8_t> rom) noexcept {
  if (rom.size() < 0x110U) {
    return false;
  }
  const std::string_view sys(
      reinterpret_cast<const char *>(rom.data() + 0x100U), 16);
  return sys.find("SEGA PICO") != std::string_view::npos;
}

void Pico::init(std::span<const std::uint8_t> rom, std::uint8_t hw_version) {
  present_ = true;
  rom_ = rom;
  hw_version_ = hw_version;
  reset();
}

void Pico::reset() {
  pen_x_ = 0x0080U;
  pen_y_ = 0x0080U;
  pen_down_ = false;
  buttons_ = 0xFFU;
  page_ = 0;
  fifo_.fill(0);
  fifo_head_ = 0;
  fifo_tail_ = 0;
  fifo_count_ = 0;
  adpcm_playing_ = false;
  adpcm_sample_ = 0;
  adpcm_step_idx_ = 0;
  adpcm_accum_ = 0;
  high_nibble_ = false;
  current_byte_ = 0;
}

void Pico::set_pen(std::uint16_t x, std::uint16_t y, bool pen_down) noexcept {
  pen_x_ = static_cast<std::uint16_t>(
      std::clamp<std::uint16_t>(x, 0x003CU, 0x017CU));
  pen_y_ = static_cast<std::uint16_t>(
      std::clamp<std::uint16_t>(y, 0x0000U, 0x01FFU));
  pen_down_ = pen_down;
}

void Pico::set_page(std::uint8_t page) noexcept {
  page_ = std::min(page, kMaxPage);
}

void Pico::set_buttons(std::uint8_t dpad_and_red) noexcept {
  buttons_ = dpad_and_red;
}

std::uint8_t Pico::read8(std::uint32_t address) const noexcept {
  const std::uint32_t reg = address & 0x1FU;
  switch (reg) {
  case 0x01:
    return hw_version_;
  case 0x03: {
    std::uint8_t b = buttons_;
    if (pen_down_) {
      b &= static_cast<std::uint8_t>(~0x80U);
    }
    return b;
  }
  case 0x05:
    return static_cast<std::uint8_t>(pen_x_ >> 8);
  case 0x07:
    return static_cast<std::uint8_t>(pen_x_ & 0xFFU);
  case 0x09:
    return static_cast<std::uint8_t>(pen_y_ >> 8);
  case 0x0B:
    return static_cast<std::uint8_t>(pen_y_ & 0xFFU);
  case 0x0D:
    return kPageBitmasks[std::min<std::uint8_t>(page_, kMaxPage)];
  case 0x10:
  case 0x11:
  case 0x12:
  case 0x13:
    // ADPCM status: bit 7 = BUSY (1 when idle/ready), bit 6 = FIFO full
    return static_cast<std::uint8_t>(
        (adpcm_playing_ ? 0x00U : 0x80U) |
        (fifo_count_ >= fifo_.size() ? 0x40U : 0x00U));
  default:
    return 0xFFU;
  }
}

void Pico::write8(std::uint32_t address, std::uint8_t value) noexcept {
  const std::uint32_t reg = address & 0x1FU;
  if (reg == 0x10U || reg == 0x11U || reg == 0x12U || reg == 0x13U) {
    if (fifo_count_ < fifo_.size()) {
      fifo_[fifo_tail_] = value;
      fifo_tail_ = static_cast<std::uint8_t>((fifo_tail_ + 1U) % fifo_.size());
      ++fifo_count_;
      adpcm_playing_ = true;
    }
  } else if (reg == 0x19U) {
    // ADPCM reset / control
    fifo_head_ = 0;
    fifo_tail_ = 0;
    fifo_count_ = 0;
    adpcm_playing_ = false;
    adpcm_sample_ = 0;
    adpcm_step_idx_ = 0;
  }
}

void Pico::adpcm_step_nibble(std::uint8_t nibble) noexcept {
  const int step = kUpdStepSize[adpcm_step_idx_ & 0x0FU];
  const int mag = nibble & 0x07;
  int delta = ((2 * mag + 1) * step) >> 3;
  if ((nibble & 0x08U) != 0U) {
    delta = -delta;
  }
  adpcm_sample_ = std::clamp(adpcm_sample_ + delta, -2048, 2047);
  const int next_idx =
      static_cast<int>(adpcm_step_idx_) + kUpdStepAdjust[nibble & 0x0FU];
  adpcm_step_idx_ = static_cast<std::uint8_t>(std::clamp(next_idx, 0, 15));
}

void Pico::mix_adpcm(std::span<std::int16_t> out_stereo,
                     std::uint32_t out_rate_hz) {
  if (!present_ || out_rate_hz == 0 || out_stereo.empty()) {
    return;
  }
  constexpr std::uint32_t kAdpcmRateHz = 8000;
  const std::size_t frames = out_stereo.size() / 2;
  for (std::size_t f = 0; f < frames; ++f) {
    adpcm_accum_ += kAdpcmRateHz;
    while (adpcm_accum_ >= out_rate_hz) {
      adpcm_accum_ -= out_rate_hz;
      if (adpcm_playing_) {
        if (!high_nibble_) {
          if (fifo_count_ == 0) {
            adpcm_playing_ = false;
          } else {
            current_byte_ = fifo_[fifo_head_];
            fifo_head_ =
                static_cast<std::uint8_t>((fifo_head_ + 1U) % fifo_.size());
            --fifo_count_;
            adpcm_step_nibble(current_byte_ >> 4);
            high_nibble_ = true;
          }
        } else {
          adpcm_step_nibble(current_byte_ & 0x0FU);
          high_nibble_ = false;
        }
      }
    }
    if (adpcm_playing_) {
      const std::int32_t s = adpcm_sample_ * 8;
      out_stereo[f * 2] = static_cast<std::int16_t>(std::clamp(
          static_cast<std::int32_t>(out_stereo[f * 2]) + s, -32768, 32767));
      out_stereo[f * 2 + 1] = static_cast<std::int16_t>(std::clamp(
          static_cast<std::int32_t>(out_stereo[f * 2 + 1]) + s, -32768, 32767));
    }
  }
}

void Pico::save(StateWriter &w) const {
  w.boolean(present_);
  if (!present_) {
    return;
  }
  w.u8(hw_version_);
  w.u16(pen_x_);
  w.u16(pen_y_);
  w.boolean(pen_down_);
  w.u8(buttons_);
  w.u8(page_);
  w.array(fifo_);
  w.u8(fifo_head_);
  w.u8(fifo_tail_);
  w.u8(fifo_count_);
  w.boolean(adpcm_playing_);
  w.i32(adpcm_sample_);
  w.u8(adpcm_step_idx_);
  w.u32(adpcm_accum_);
  w.boolean(high_nibble_);
  w.u8(current_byte_);
}

void Pico::load(StateReader &r) {
  present_ = r.boolean();
  if (!present_) {
    return;
  }
  hw_version_ = r.u8();
  pen_x_ = r.u16();
  pen_y_ = r.u16();
  pen_down_ = r.boolean();
  buttons_ = r.u8();
  page_ = r.u8();
  r.array(fifo_);
  fifo_head_ = r.u8();
  fifo_tail_ = r.u8();
  fifo_count_ = r.u8();
  adpcm_playing_ = r.boolean();
  adpcm_sample_ = r.i32();
  adpcm_step_idx_ = r.u8();
  adpcm_accum_ = r.u32();
  high_nibble_ = r.boolean();
  current_byte_ = r.u8();
}

} // namespace tessera::md
