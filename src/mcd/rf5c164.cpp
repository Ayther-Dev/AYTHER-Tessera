#include "mcd/rf5c164.hpp"

#include <algorithm>

namespace tessera::mcd {

Rf5c164::Rf5c164() : wave_ram_(kWaveRamSize, 0) { reset(); }

void Rf5c164::reset() {
  std::fill(wave_ram_.begin(), wave_ram_.end(), std::uint8_t{0});
  for (auto &ch : channels_) {
    ch = Channel{};
  }
  ctrl_ = 0;
  chan_on_off_ = 0xFF;
  resample_accum_ = 0;
  last_l_ = 0;
  last_r_ = 0;
  events_.clear();
}

std::uint8_t Rf5c164::read(std::uint32_t offset) const {
  const std::uint32_t addr = offset & 0x3FFFU;
  if (addr >= 0x2000U) {
    const std::uint32_t bank = ctrl_ & 0x0FU;
    const std::uint32_t ram_off = (bank << 12) | ((addr >> 1) & 0x0FFFU);
    return wave_ram_[ram_off];
  }
  const std::uint32_t reg = (addr >> 1) & 0x1FU;
  if (reg >= 0x10U && reg < 0x20U) {
    const std::size_t ch = (reg - 0x10U) >> 1;
    const std::uint32_t byte_addr = (channels_[ch].addr >> 11) & 0xFFFFU;
    return (reg & 1U) ? static_cast<std::uint8_t>(byte_addr >> 8)
                      : static_cast<std::uint8_t>(byte_addr & 0xFFU);
  }
  return 0xFFU;
}

void Rf5c164::emit_event(md::AudioEventType type, std::uint8_t ch,
                         std::uint32_t reg, std::uint32_t data,
                         std::uint64_t t_global, std::uint32_t t_frame,
                         std::uint32_t t_cycles) {
  md::AudioEvent ev{};
  ev.t_global = t_global;
  ev.t_frame = t_frame;
  ev.t_cycles = t_cycles;
  ev.source = static_cast<std::uint8_t>(md::AudioSource::pcm);
  ev.type = static_cast<std::uint8_t>(type);
  ev.channel = ch;
  ev.schema = md::kAudioEventSchema;
  ev.group = 0;
  ev.reg = reg;
  ev.data = data;
  events_.push_back(ev);
}

void Rf5c164::write(std::uint32_t offset, std::uint8_t val,
                    std::uint64_t t_global, std::uint32_t t_frame,
                    std::uint32_t t_cycles) {
  const std::uint32_t addr = offset & 0x3FFFU;
  if (addr >= 0x2000U) {
    const std::uint32_t bank = ctrl_ & 0x0FU;
    const std::uint32_t ram_off = (bank << 12) | ((addr >> 1) & 0x0FFFU);
    wave_ram_[ram_off] = val;
    return;
  }

  const std::uint32_t reg = (addr >> 1) & 0x1FU;
  const std::uint8_t ch_idx = ctrl_ & 0x07U;
  auto &ch = channels_[ch_idx];

  switch (reg) {
  case 0x00: // ENV
    ch.env = val;
    if (ch.active) {
      emit_event(md::AudioEventType::volume, ch_idx, 0,
                 static_cast<std::uint32_t>(ch.env) |
                     (static_cast<std::uint32_t>(ch.pan) << 8),
                 t_global, t_frame, t_cycles);
    }
    break;
  case 0x01: // PAN
    ch.pan = val;
    if (ch.active) {
      emit_event(md::AudioEventType::volume, ch_idx, 0,
                 static_cast<std::uint32_t>(ch.env) |
                     (static_cast<std::uint32_t>(ch.pan) << 8),
                 t_global, t_frame, t_cycles);
    }
    break;
  case 0x02: // FDL
    ch.fd = static_cast<std::uint16_t>((ch.fd & 0xFF00U) | val);
    if (ch.active) {
      emit_event(md::AudioEventType::pitch, ch_idx, 0, ch.fd, t_global, t_frame,
                 t_cycles);
    }
    break;
  case 0x03: // FDH
    ch.fd = static_cast<std::uint16_t>((ch.fd & 0x00FFU) |
                                       (static_cast<std::uint16_t>(val) << 8));
    if (ch.active) {
      emit_event(md::AudioEventType::pitch, ch_idx, 0, ch.fd, t_global, t_frame,
                 t_cycles);
    }
    break;
  case 0x04: // LSL
    ch.ls = static_cast<std::uint16_t>((ch.ls & 0xFF00U) | val);
    break;
  case 0x05: // LSH
    ch.ls = static_cast<std::uint16_t>((ch.ls & 0x00FFU) |
                                       (static_cast<std::uint16_t>(val) << 8));
    break;
  case 0x06: // ST
    ch.st = val;
    break;
  case 0x07: // CTRL
    ctrl_ = val;
    break;
  case 0x08: { // CHAN ON/OFF (active low: 0 = ON, 1 = OFF)
    const std::uint8_t prev = chan_on_off_;
    chan_on_off_ = val;
    for (std::uint8_t i = 0; i < kChannels; ++i) {
      const bool was_on = (prev & (1U << i)) == 0U;
      const bool now_on = (val & (1U << i)) == 0U;
      auto &c = channels_[i];
      if (!was_on && now_on) {
        c.active = true;
        c.addr = static_cast<std::uint32_t>(c.st) << 19;
        const std::uint32_t ev_reg = static_cast<std::uint32_t>(c.st) |
                                     (static_cast<std::uint32_t>(c.ls) << 8);
        const std::uint32_t ev_data =
            static_cast<std::uint32_t>(c.fd) |
            (static_cast<std::uint32_t>(c.env) << 16) |
            (static_cast<std::uint32_t>(c.pan) << 24);
        emit_event(md::AudioEventType::note_on, i, ev_reg, ev_data, t_global,
                   t_frame, t_cycles);
      } else if (was_on && !now_on) {
        c.active = false;
        const std::uint32_t ev_reg = static_cast<std::uint32_t>(c.st) |
                                     (static_cast<std::uint32_t>(c.ls) << 8);
        emit_event(md::AudioEventType::note_off, i, ev_reg, 0, t_global,
                   t_frame, t_cycles);
      }
    }
    break;
  }
  default:
    break;
  }
}

void Rf5c164::step_one_chip_sample(std::int32_t &out_l, std::int32_t &out_r) {
  out_l = 0;
  out_r = 0;
  if ((ctrl_ & 0x80U) == 0U) {
    return;
  }
  for (std::size_t i = 0; i < kChannels; ++i) {
    auto &ch = channels_[i];
    if (!ch.active) {
      continue;
    }
    const std::uint16_t ram_idx =
        static_cast<std::uint16_t>((ch.addr >> 11) & 0xFFFFU);
    const std::uint8_t raw = wave_ram_[ram_idx];
    if (raw == 0xFFU) {
      ch.addr = static_cast<std::uint32_t>(ch.ls) << 11;
      continue;
    }

    const std::int32_t mag = static_cast<std::int32_t>(raw & 0x7FU);
    const std::int32_t signed_pcm = (raw & 0x80U) ? mag : -mag;
    const std::int32_t env_scaled =
        signed_pcm * static_cast<std::int32_t>(ch.env);

    const bool muted = ((mute_mask_ >> (10U + i)) & 1U) != 0U;
    if (!muted) {
      const std::int32_t pan_l = static_cast<std::int32_t>(ch.pan & 0x0FU);
      const std::int32_t pan_r =
          static_cast<std::int32_t>((ch.pan >> 4) & 0x0FU);
      out_l += (env_scaled * pan_l) >> 6;
      out_r += (env_scaled * pan_r) >> 6;
    }

    ch.addr = (ch.addr + ch.fd) & ((65536U << 11) - 1U);
  }
}

void Rf5c164::render_stereo(std::span<std::int16_t> out_stereo,
                            std::uint32_t out_rate_hz) {
  if (out_rate_hz == 0) {
    return;
  }
  const std::size_t frames = out_stereo.size() / 2;
  for (std::size_t f = 0; f < frames; ++f) {
    resample_accum_ += kChipRateHz;
    while (resample_accum_ >= out_rate_hz) {
      resample_accum_ -= out_rate_hz;
      step_one_chip_sample(last_l_, last_r_);
    }
    const std::int32_t mix_l = std::clamp(
        static_cast<std::int32_t>(out_stereo[f * 2]) + last_l_, -32768, 32767);
    const std::int32_t mix_r =
        std::clamp(static_cast<std::int32_t>(out_stereo[f * 2 + 1]) + last_r_,
                   -32768, 32767);
    out_stereo[f * 2] = static_cast<std::int16_t>(mix_l);
    out_stereo[f * 2 + 1] = static_cast<std::int16_t>(mix_r);
  }
}

std::vector<md::AudioEvent> Rf5c164::take_events() {
  std::vector<md::AudioEvent> out;
  out.swap(events_);
  return out;
}

void Rf5c164::save(md::StateWriter &w) const {
  w.bytes(wave_ram_);
  for (const auto &ch : channels_) {
    w.u8(ch.env);
    w.u8(ch.pan);
    w.u16(ch.fd);
    w.u16(ch.ls);
    w.u8(ch.st);
    w.u32(ch.addr);
    w.boolean(ch.active);
  }
  w.u8(ctrl_);
  w.u8(chan_on_off_);
  w.u32(resample_accum_);
  w.i32(last_l_);
  w.i32(last_r_);
}

void Rf5c164::load(md::StateReader &r) {
  r.bytes(wave_ram_);
  for (auto &ch : channels_) {
    ch.env = r.u8();
    ch.pan = r.u8();
    ch.fd = r.u16();
    ch.ls = r.u16();
    ch.st = r.u8();
    ch.addr = r.u32();
    ch.active = r.boolean();
  }
  ctrl_ = r.u8();
  chan_on_off_ = r.u8();
  resample_accum_ = r.u32();
  last_l_ = r.i32();
  last_r_ = r.i32();
}

} // namespace tessera::mcd
