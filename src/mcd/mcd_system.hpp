#pragma once

#include "mcd/bios.hpp"
#include "mcd/buram.hpp"
#include "mcd/cd_drive.hpp"
#include "mcd/disc_image.hpp"
#include "mcd/gate_array.hpp"
#include "mcd/rf5c164.hpp"
#include "mcd/sub68k.hpp"
#include "md/bus.hpp"
#include "md/system.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace tessera::mcd {

class McdSystem final : public md::IMcdBusExpansion {
public:
  McdSystem(std::vector<std::uint8_t> bios_bytes, DiscImage disc,
            md::MachineConfig cfg,
            std::span<const std::uint8_t> initial_buram = {});

  void reset();
  void soft_reset();
  void run_frame();

  void set_pad(unsigned port, std::uint16_t pressed) noexcept {
    md_.set_pad(port, pressed);
  }
  void set_audio_mute(std::uint32_t mask18) noexcept {
    md_.set_audio_mute(mask18);
    pcm_.set_mute_mask(mask18);
  }

  [[nodiscard]] std::uint64_t frame() const noexcept { return md_.frame(); }
  [[nodiscard]] std::uint64_t frame_ticks() const noexcept {
    return md::cycles_per_frame(md_.config().standard);
  }
  [[nodiscard]] std::uint64_t logical_tick() const noexcept {
    return md_.frame() * frame_ticks();
  }
  [[nodiscard]] std::uint64_t tick_hz() const noexcept {
    return md::master_hz(md_.config().standard);
  }

  [[nodiscard]] const std::vector<std::uint32_t> &
  frame_pixels() const noexcept {
    return md_.renderer().frame();
  }
  [[nodiscard]] std::uint32_t width() const noexcept {
    return md_.renderer().size().width;
  }
  [[nodiscard]] std::uint32_t height() const noexcept {
    return md_.renderer().size().height;
  }
  [[nodiscard]] std::span<const std::int16_t> audio() const noexcept {
    return mixed_audio_;
  }

  [[nodiscard]] md::System &md_system() noexcept { return md_; }
  [[nodiscard]] const md::System &md_system() const noexcept { return md_; }
  [[nodiscard]] GateArray &gate_array() noexcept { return ga_; }
  [[nodiscard]] const GateArray &gate_array() const noexcept { return ga_; }
  [[nodiscard]] Sub68k &sub_cpu() noexcept { return sub_; }
  [[nodiscard]] Rf5c164 &pcm() noexcept { return pcm_; }
  [[nodiscard]] CdDrive &cd_drive() noexcept { return cd_; }
  [[nodiscard]] BuRam &buram() noexcept { return buram_; }
  [[nodiscard]] const BuRam &buram() const noexcept { return buram_; }

  [[nodiscard]] std::vector<std::uint8_t> save_state() const;
  [[nodiscard]] bool restore_state(std::span<const std::uint8_t> bytes);

  // md::IMcdBusExpansion
  std::uint8_t mcd_read8(std::uint32_t addr) override;
  std::uint16_t mcd_read16(std::uint32_t addr) override;
  void mcd_write8(std::uint32_t addr, std::uint8_t val) override;
  void mcd_write16(std::uint32_t addr, std::uint16_t val) override;

private:
  void wire_subsystems();

  DiscImage disc_;
  md::System md_;
  GateArray ga_;
  Sub68k sub_;
  Rf5c164 pcm_;
  CdDrive cd_;
  BuRam buram_;
  std::vector<std::int16_t> mixed_audio_;
};

} // namespace tessera::mcd
