#include "mcd/mcd_system.hpp"

#include "md/state_io.hpp"

#include <algorithm>
#include <array>

namespace tessera::mcd {
namespace {

constexpr std::array<std::uint8_t, 4> kMcdStateMagic = {'M', 'C', 'D', '1'};
constexpr std::uint32_t kMcdStateVersion = 1;

} // namespace

McdSystem::McdSystem(std::vector<std::uint8_t> bios_bytes, DiscImage disc,
                     md::MachineConfig cfg,
                     std::span<const std::uint8_t> initial_buram)
    : disc_(std::move(disc)), md_(bios_bytes, cfg), sub_(ga_) {
  ga_.set_bios(bios_bytes);
  if (!initial_buram.empty()) {
    buram_.load_internal_bytes(initial_buram);
  }
  wire_subsystems();
  reset();
}

void McdSystem::wire_subsystems() {
  md_.bus().attach_mcd(this);
  cd_.attach_disc(&disc_);

  ga_.set_pcm_hooks([this](std::uint32_t off) { return pcm_.read(off); },
                    [this](std::uint32_t off, std::uint8_t v) {
                      pcm_.write(off, v, logical_tick(),
                                 static_cast<std::uint32_t>(md_.frame()), 0);
                    });

  ga_.set_buram_hooks(
      [this](std::uint32_t off) { return buram_.read_internal(off); },
      [this](std::uint32_t off, std::uint8_t v) {
        buram_.write_internal(off, v);
      });

  ga_.set_pcm_dma_sink(
      [this](std::uint32_t dst_addr, std::span<const std::uint16_t> words) {
        auto ram = pcm_.wave_ram_mut();
        std::uint32_t addr = dst_addr & 0xFFFFU;
        for (const std::uint16_t w : words) {
          ram[addr] = static_cast<std::uint8_t>(w >> 8);
          ram[(addr + 1U) & 0xFFFFU] = static_cast<std::uint8_t>(w & 0xFFU);
          addr = (addr + 2U) & 0xFFFFU;
        }
      });

  ga_.set_cdd_hooks(
      [this](std::uint32_t reg_off) { return cd_.read_reg(reg_off); },
      [this](std::uint32_t reg_off, std::uint16_t v) {
        cd_.write_reg(reg_off, v, ga_);
      });
}

void McdSystem::reset() {
  ga_.reset();
  pcm_.reset();
  cd_.reset();
  buram_.reset();
  md_.reset();
  sub_.reset();
}

void McdSystem::soft_reset() {
  md_.soft_reset();
  sub_.reset();
}

void McdSystem::run_frame() {
  md_.run_frame();

  const bool pal = (md_.config().standard == md::Standard::pal);
  const int sub_cycles = pal ? 250000 : 208333;
  (void)sub_.step_cycles(sub_cycles);

  const auto base_audio = md_.audio();
  mixed_audio_.assign(base_audio.begin(), base_audio.end());
  pcm_.render_stereo(mixed_audio_, 48000);
  cd_.step_frame(ga_, mixed_audio_, 48000, pal);
  (void)pcm_.take_events();
}

std::uint8_t McdSystem::mcd_read8(std::uint32_t addr) {
  if (addr >= 0x400000U && addr <= 0x7FFFFFU) {
    return buram_.read_cart(addr);
  }
  return ga_.main_read8(addr);
}

std::uint16_t McdSystem::mcd_read16(std::uint32_t addr) {
  if (addr >= 0x400000U && addr <= 0x7FFFFFU) {
    return static_cast<std::uint16_t>(0xFF00U | buram_.read_cart(addr + 1U));
  }
  return ga_.main_read16(addr);
}

void McdSystem::mcd_write8(std::uint32_t addr, std::uint8_t val) {
  if (addr >= 0x400000U && addr <= 0x7FFFFFU) {
    buram_.write_cart(addr, val);
    return;
  }
  ga_.main_write8(addr, val);
}

void McdSystem::mcd_write16(std::uint32_t addr, std::uint16_t val) {
  if (addr >= 0x400000U && addr <= 0x7FFFFFU) {
    buram_.write_cart(addr + 1U, static_cast<std::uint8_t>(val & 0xFFU));
    return;
  }
  ga_.main_write16(addr, val);
}

std::vector<std::uint8_t> McdSystem::save_state() const {
  std::vector<std::uint8_t> out;
  md::StateWriter w(out);
  w.bytes(kMcdStateMagic);
  w.u32(kMcdStateVersion);

  const auto md_bytes = md_.save_state();
  w.u32(static_cast<std::uint32_t>(md_bytes.size()));
  w.bytes(md_bytes);

  ga_.save(w);
  sub_.save(w);
  pcm_.save(w);
  cd_.save(w);
  buram_.save(w);
  return out;
}

bool McdSystem::restore_state(std::span<const std::uint8_t> bytes) {
  md::StateReader r(bytes);
  std::array<std::uint8_t, 4> magic{};
  r.bytes(magic);
  if (!r.ok() || magic != kMcdStateMagic) {
    return false;
  }
  const std::uint32_t ver = r.u32();
  if (!r.ok() || ver != kMcdStateVersion) {
    return false;
  }

  const std::uint32_t md_sz = r.u32();
  if (!r.ok() || md_sz == 0) {
    return false;
  }
  std::vector<std::uint8_t> md_bytes(md_sz);
  r.bytes(md_bytes);
  if (!r.ok() || !md_.load_state(md_bytes)) {
    return false;
  }

  ga_.load(r);
  sub_.load(r);
  pcm_.load(r);
  cd_.load(r);
  buram_.load(r);
  return r.finished();
}

} // namespace tessera::mcd
