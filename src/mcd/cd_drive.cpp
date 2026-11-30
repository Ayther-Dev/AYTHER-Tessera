#include "mcd/cd_drive.hpp"

#include <algorithm>

namespace tessera::mcd {
namespace {

std::uint8_t to_bcd(std::uint32_t v) noexcept {
  const std::uint32_t tens = (v / 10U) % 10U;
  const std::uint32_t ones = v % 10U;
  return static_cast<std::uint8_t>((tens << 4) | ones);
}

std::uint32_t from_bcd(std::uint8_t b) noexcept {
  return static_cast<std::uint32_t>((b >> 4) * 10U + (b & 0x0FU));
}

void lba_to_msf(std::uint32_t lba, std::uint8_t &m, std::uint8_t &s,
                std::uint8_t &f) noexcept {
  const std::uint32_t total = lba + 150U; // 2 sec lead-in offset
  f = static_cast<std::uint8_t>(total % 75U);
  s = static_cast<std::uint8_t>((total / 75U) % 60U);
  m = static_cast<std::uint8_t>(total / (75U * 60U));
}

std::uint32_t msf_to_lba(std::uint8_t m, std::uint8_t s,
                         std::uint8_t f) noexcept {
  const std::uint32_t total = (static_cast<std::uint32_t>(m) * 60U + s) * 75U + f;
  return total >= 150U ? (total - 150U) : 0U;
}

std::uint32_t pack_rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                        std::uint8_t a = 255) noexcept {
  return static_cast<std::uint32_t>(r) |
         (static_cast<std::uint32_t>(g) << 8) |
         (static_cast<std::uint32_t>(b) << 16) |
         (static_cast<std::uint32_t>(a) << 24);
}

} // namespace

void CdgDecoder::reset() {
  screen_.fill(0);
  palette_.fill(pack_rgba(0, 0, 0, 255));
  border_color_ = 0;
  transparent_color_ = 0;
  h_offset_ = 0;
  v_offset_ = 0;
}

void CdgDecoder::feed_subchannel(std::span<const std::uint8_t, 96> rw) {
  for (std::size_t i = 0; i < 4; ++i) {
    feed_packet(rw.subspan(i * 24, 24).template first<24>());
  }
}

void CdgDecoder::feed_packet(std::span<const std::uint8_t, 24> pkt) {
  const std::uint8_t cmd = pkt[0] & 0x3FU;
  if (cmd != 0x09U) { // TV Graphics (CD+G)
    return;
  }
  const std::uint8_t instr = pkt[1] & 0x3FU;
  const auto data = pkt.subspan(4, 16);

  switch (instr) {
  case 1: { // Memory Preset
    const std::uint8_t color = data[0] & 0x0FU;
    const std::uint8_t repeat = data[1] & 0x0FU;
    if (repeat == 0U) {
      screen_.fill(color);
    }
    break;
  }
  case 2: { // Border Preset
    border_color_ = data[0] & 0x0FU;
    break;
  }
  case 6:    // Tile Block Normal
  case 38: { // Tile Block XOR
    const bool is_xor = (instr == 38U);
    const std::uint8_t col0 = data[0] & 0x0FU;
    const std::uint8_t col1 = data[1] & 0x0FU;
    const std::uint32_t row = data[2] & 0x1FU;
    const std::uint32_t col = data[3] & 0x3FU;
    const std::uint32_t base_x = col * kTileW;
    const std::uint32_t base_y = row * kTileH;
    for (std::uint32_t y = 0; y < kTileH; ++y) {
      const std::uint8_t row_bits = data[4 + y] & 0x3FU;
      for (std::uint32_t x = 0; x < kTileW; ++x) {
        const std::uint32_t px = base_x + x;
        const std::uint32_t py = base_y + y;
        if (px >= kWidth || py >= kHeight) {
          continue;
        }
        const bool bit = ((row_bits >> (5U - x)) & 1U) != 0U;
        const std::uint8_t c = bit ? col1 : col0;
        const std::size_t idx = static_cast<std::size_t>(py) * kWidth + px;
        screen_[idx] = is_xor ? static_cast<std::uint8_t>((screen_[idx] ^ c) & 0x0FU)
                              : c;
      }
    }
    break;
  }
  case 20: // Scroll Preset
  case 24: { // Scroll Copy
    const std::uint8_t h_cmd = (data[1] >> 4) & 0x03U;
    const std::uint8_t v_cmd = (data[2] >> 4) & 0x03U;
    h_offset_ = data[1] & 0x07U;
    v_offset_ = data[2] & 0x0FU;
    (void)h_cmd;
    (void)v_cmd;
    break;
  }
  case 28: { // Define Transparent Color
    transparent_color_ = data[0] & 0x0FU;
    break;
  }
  case 30:   // Load Color Table Low (0..7)
  case 31: { // Load Color Table High (8..15)
    const std::size_t base = (instr == 31U) ? 8U : 0U;
    for (std::size_t i = 0; i < 8; ++i) {
      const std::uint8_t hi = data[i * 2] & 0x3FU;
      const std::uint8_t lo = data[i * 2 + 1] & 0x3FU;
      const std::uint8_t r4 = (hi >> 2) & 0x0FU;
      const std::uint8_t g4 = static_cast<std::uint8_t>(((hi & 0x03U) << 2) |
                                                        ((lo >> 4) & 0x03U));
      const std::uint8_t b4 = lo & 0x0FU;
      palette_[base + i] = pack_rgba(
          static_cast<std::uint8_t>(r4 * 17U),
          static_cast<std::uint8_t>(g4 * 17U),
          static_cast<std::uint8_t>(b4 * 17U));
    }
    break;
  }
  default:
    break;
  }
}

void CdgDecoder::render_rgba(std::span<std::uint8_t> out_rgba) const {
  const std::size_t needed = static_cast<std::size_t>(kWidth) * kHeight * 4;
  if (out_rgba.size() < needed) {
    return;
  }
  for (std::size_t i = 0; i < kWidth * kHeight; ++i) {
    const std::uint32_t c = palette_[screen_[i] & 0x0FU];
    out_rgba[i * 4 + 0] = static_cast<std::uint8_t>(c & 0xFFU);
    out_rgba[i * 4 + 1] = static_cast<std::uint8_t>((c >> 8) & 0xFFU);
    out_rgba[i * 4 + 2] = static_cast<std::uint8_t>((c >> 16) & 0xFFU);
    out_rgba[i * 4 + 3] = static_cast<std::uint8_t>((c >> 24) & 0xFFU);
  }
}

void CdgDecoder::save(md::StateWriter &w) const {
  w.bytes(screen_);
  for (const auto c : palette_)
    w.u32(c);
  w.u8(border_color_);
  w.u8(transparent_color_);
  w.u8(h_offset_);
  w.u8(v_offset_);
}

void CdgDecoder::load(md::StateReader &r) {
  r.bytes(screen_);
  for (auto &c : palette_)
    c = r.u32();
  border_color_ = r.u8();
  transparent_color_ = r.u8();
  h_offset_ = r.u8();
  v_offset_ = r.u8();
}

void CdDrive::reset() {
  status_ = disc_ && disc_->is_loaded() ? DriveStatus::Stopped
                                         : DriveStatus::NoDisc;
  current_lba_ = 0;
  sector_accum_ = 0;
  reg_fader_ = 0x0400;
  reg_ctrl_ = 0;
  cdd_status_.fill(0);
  cdd_cmd_.fill(0);
  cdda_sector_pcm_.fill(0);
  cdda_pos_ = kSamplesPerSector;
  cdda_resample_accum_ = 0;
  current_sector_is_audio_ = false;
  cdg_.reset();
}

void CdDrive::attach_disc(const DiscImage *disc) {
  disc_ = disc;
  reset();
}

std::uint16_t CdDrive::read_reg(std::uint32_t reg_off) const {
  if (reg_off == 0x34U) {
    return reg_fader_;
  }
  if (reg_off == 0x36U) {
    return reg_ctrl_;
  }
  if (reg_off >= 0x38U && reg_off <= 0x40U) {
    return cdd_status_[(reg_off - 0x38U) >> 1];
  }
  if (reg_off >= 0x42U && reg_off <= 0x4AU) {
    return cdd_cmd_[(reg_off - 0x42U) >> 1];
  }
  return 0;
}

void CdDrive::write_reg(std::uint32_t reg_off, std::uint16_t val,
                        GateArray &ga) {
  if (reg_off == 0x34U) {
    reg_fader_ = static_cast<std::uint16_t>(val & 0x7FFEU);
    return;
  }
  if (reg_off == 0x36U) {
    const bool hock_edge = ((reg_ctrl_ & 0x0004U) == 0U) && ((val & 0x0004U) != 0U);
    reg_ctrl_ = val;
    if (hock_edge) {
      execute_cdd_command(ga);
      ga.raise_sub_irq(4); // INT4: CDD interrupt
    }
    return;
  }
  if (reg_off >= 0x42U && reg_off <= 0x4AU) {
    cdd_cmd_[(reg_off - 0x42U) >> 1] = val;
    if (reg_off == 0x4AU) {
      execute_cdd_command(ga);
      ga.raise_sub_irq(4);
    }
  }
}

void CdDrive::update_status_playing() {
  std::uint8_t m = 0;
  std::uint8_t s = 0;
  std::uint8_t f = 0;
  lba_to_msf(current_lba_, m, s, f);
  const std::uint8_t bm = to_bcd(m);
  const std::uint8_t bs = to_bcd(s);
  const std::uint8_t bf = to_bcd(f);
  cdd_status_[0] = static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(status_) << 8) | 0x0000U);
  cdd_status_[1] = static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(bm >> 4) << 8) | (bm & 0x0FU));
  cdd_status_[2] = static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(bs >> 4) << 8) | (bs & 0x0FU));
  cdd_status_[3] = static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(bf >> 4) << 8) | (bf & 0x0FU));
  cdd_status_[4] = 0;
}

void CdDrive::execute_cdd_command(GateArray & /*ga*/) {
  if (!disc_ || !disc_->is_loaded()) {
    status_ = DriveStatus::NoDisc;
    cdd_status_[0] = static_cast<std::uint16_t>(DriveStatus::NoDisc) << 8;
    return;
  }

  const std::uint8_t cmd = static_cast<std::uint8_t>((cdd_cmd_[0] >> 8) & 0x0FU);
  switch (cmd) {
  case 0x00: // Drive Status
    update_status_playing();
    break;
  case 0x01: // Stop
    status_ = DriveStatus::Stopped;
    current_lba_ = 0;
    cdda_pos_ = kSamplesPerSector;
    update_status_playing();
    break;
  case 0x02: { // Read TOC
    const std::uint8_t sub_cmd =
        static_cast<std::uint8_t>((cdd_cmd_[1] >> 8) & 0x0FU);
    const auto &tracks = disc_->tracks();
    if (sub_cmd == 0x00) {
      cdd_status_[0] = static_cast<std::uint16_t>(status_) << 8;
      cdd_status_[1] = 0x0001U;
      cdd_status_[2] = static_cast<std::uint16_t>(
          to_bcd(static_cast<std::uint32_t>(tracks.size())));
    } else if (sub_cmd == 0x02) {
      std::uint8_t m = 0, s = 0, f = 0;
      lba_to_msf(disc_->total_sectors(), m, s, f);
      cdd_status_[0] = static_cast<std::uint16_t>(status_) << 8;
      cdd_status_[1] = to_bcd(m);
      cdd_status_[2] = to_bcd(s);
      cdd_status_[3] = to_bcd(f);
    } else {
      update_status_playing();
    }
    break;
  }
  case 0x03:   // Play
  case 0x04: { // Seek
    const std::uint8_t m = static_cast<std::uint8_t>(
        from_bcd(static_cast<std::uint8_t>(((cdd_cmd_[1] >> 8) & 0x0FU) * 16U +
                                           (cdd_cmd_[1] & 0x0FU))));
    const std::uint8_t s = static_cast<std::uint8_t>(
        from_bcd(static_cast<std::uint8_t>(((cdd_cmd_[2] >> 8) & 0x0FU) * 16U +
                                           (cdd_cmd_[2] & 0x0FU))));
    const std::uint8_t f = static_cast<std::uint8_t>(
        from_bcd(static_cast<std::uint8_t>(((cdd_cmd_[3] >> 8) & 0x0FU) * 16U +
                                           (cdd_cmd_[3] & 0x0FU))));
    current_lba_ = std::min(msf_to_lba(m, s, f),
                            disc_->total_sectors() > 0 ? disc_->total_sectors() - 1
                                                       : 0U);
    status_ = (cmd == 0x03) ? DriveStatus::Playing : DriveStatus::Paused;
    cdda_pos_ = kSamplesPerSector;
    read_current_sector_audio();
    update_status_playing();
    break;
  }
  case 0x06: // Pause
    status_ = DriveStatus::Paused;
    update_status_playing();
    break;
  case 0x07: // Resume
    status_ = DriveStatus::Playing;
    update_status_playing();
    break;
  default:
    update_status_playing();
    break;
  }
}

void CdDrive::read_current_sector_audio() {
  current_sector_is_audio_ = false;
  if (!disc_ || !disc_->is_loaded() || current_lba_ >= disc_->total_sectors()) {
    return;
  }
  const DiscTrack *tr = disc_->find_track(current_lba_);
  if (!tr) {
    return;
  }

  std::array<std::uint8_t, 96> rw{};
  if (disc_->read_subchannel_rw(current_lba_, rw)) {
    cdg_.feed_subchannel(rw);
  }

  if (tr->mode == TrackMode::Audio) {
    std::array<std::uint8_t, 2352> raw{};
    if (disc_->read_sector_2352(current_lba_, raw)) {
      for (std::size_t i = 0; i < kSamplesPerSector * 2; ++i) {
        const std::uint16_t lo = raw[i * 2];
        const std::uint16_t hi = raw[i * 2 + 1];
        cdda_sector_pcm_[i] = static_cast<std::int16_t>(lo | (hi << 8));
      }
      cdda_pos_ = 0;
      current_sector_is_audio_ = true;
    }
  }
}

void CdDrive::step_frame(GateArray &ga, std::span<std::int16_t> out_stereo,
                         std::uint32_t out_rate_hz, bool pal) {
  if (!disc_ || !disc_->is_loaded() || status_ != DriveStatus::Playing) {
    return;
  }

  const std::uint32_t fps = pal ? 50U : 60U;
  sector_accum_ += 75U;
  while (sector_accum_ >= fps) {
    sector_accum_ -= fps;
    const DiscTrack *tr = disc_->find_track(current_lba_);
    if (tr && tr->mode != TrackMode::Audio) {
      std::array<std::uint8_t, 2048> sec{};
      if (disc_->read_sector_2048(current_lba_, sec)) {
        std::array<std::uint16_t, 1024> words{};
        for (std::size_t i = 0; i < 1024; ++i) {
          words[i] = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(sec[i * 2]) << 8) | sec[i * 2 + 1]);
        }
        ga.execute_cdc_dma(words);
        ga.raise_sub_irq(5); // INT5: CDC sector ready
      }
    }
    if (current_lba_ + 1 < disc_->total_sectors()) {
      ++current_lba_;
    } else {
      status_ = DriveStatus::Paused;
      break;
    }
  }

  if (out_rate_hz == 0 || out_stereo.empty()) {
    return;
  }

  const std::size_t frames = out_stereo.size() / 2;
  const std::int32_t fader_gain =
      static_cast<std::int32_t>(std::min<std::uint16_t>(reg_fader_, 0x0400U));

  for (std::size_t f = 0; f < frames; ++f) {
    cdda_resample_accum_ += kCdAudioRateHz;
    while (cdda_resample_accum_ >= out_rate_hz) {
      cdda_resample_accum_ -= out_rate_hz;
      if (cdda_pos_ >= kSamplesPerSector) {
        read_current_sector_audio();
      }
      if (current_sector_is_audio_ && cdda_pos_ < kSamplesPerSector) {
        ++cdda_pos_;
      }
    }
    if (current_sector_is_audio_ && cdda_pos_ > 0 &&
        cdda_pos_ <= kSamplesPerSector) {
      const std::size_t idx = (cdda_pos_ - 1) * 2;
      const std::int32_t sl =
          (static_cast<std::int32_t>(cdda_sector_pcm_[idx]) * fader_gain) >> 10;
      const std::int32_t sr =
          (static_cast<std::int32_t>(cdda_sector_pcm_[idx + 1]) * fader_gain) >>
          10;
      out_stereo[f * 2] = static_cast<std::int16_t>(
          std::clamp(static_cast<std::int32_t>(out_stereo[f * 2]) + sl, -32768,
                     32767));
      out_stereo[f * 2 + 1] = static_cast<std::int16_t>(
          std::clamp(static_cast<std::int32_t>(out_stereo[f * 2 + 1]) + sr,
                     -32768, 32767));
    }
  }
}

void CdDrive::save(md::StateWriter &w) const {
  w.u8(static_cast<std::uint8_t>(status_));
  w.u32(current_lba_);
  w.u32(sector_accum_);
  w.u16(reg_fader_);
  w.u16(reg_ctrl_);
  for (const auto v : cdd_status_)
    w.u16(v);
  for (const auto v : cdd_cmd_)
    w.u16(v);
  w.u32(cdda_pos_);
  w.u32(cdda_resample_accum_);
  w.boolean(current_sector_is_audio_);
  for (const auto s : cdda_sector_pcm_)
    w.u16(static_cast<std::uint16_t>(s));
  cdg_.save(w);
}

void CdDrive::load(md::StateReader &r) {
  status_ = static_cast<DriveStatus>(r.u8());
  current_lba_ = r.u32();
  sector_accum_ = r.u32();
  reg_fader_ = r.u16();
  reg_ctrl_ = r.u16();
  for (auto &v : cdd_status_)
    v = r.u16();
  for (auto &v : cdd_cmd_)
    v = r.u16();
  cdda_pos_ = r.u32();
  cdda_resample_accum_ = r.u32();
  current_sector_is_audio_ = r.boolean();
  for (auto &s : cdda_sector_pcm_)
    s = static_cast<std::int16_t>(r.u16());
  cdg_.load(r);
}

} // namespace tessera::mcd
