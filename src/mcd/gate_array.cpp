#include "mcd/gate_array.hpp"

#include <algorithm>

namespace tessera::mcd {
namespace {

constexpr std::uint32_t kStopwatchSubCycles = 384; // ~30.72 us @ 12.5 MHz
constexpr std::uint32_t kInt3SubCyclesPerTick = 384;

std::uint16_t read_be16(std::span<const std::uint8_t> mem, std::size_t off) {
  return static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(mem[off]) << 8) | mem[off + 1]);
}

void write_be16(std::span<std::uint8_t> mem, std::size_t off,
                std::uint16_t val) {
  mem[off] = static_cast<std::uint8_t>(val >> 8);
  mem[off + 1] = static_cast<std::uint8_t>(val & 0xFFU);
}

} // namespace

GateArray::GateArray()
    : bios_rom_(kBiosSize, 0), prg_ram_(kPrgRamSize, 0),
      word_ram_(kWordRamSize, 0) {
  reset();
}

void GateArray::reset() {
  std::fill(prg_ram_.begin(), prg_ram_.end(), std::uint8_t{0});
  std::fill(word_ram_.begin(), word_ram_.end(), std::uint8_t{0});
  reg_reset_ = 0x0002;    // SBRQ=1, SRES=0
  reg_mem_mode_ = 0x0001; // RET=1 (2M mode, Main owns Word-RAM)
  reg_cdc_mode_ = 0;
  reg_hint_vector_ = 0xFFFF;
  reg_cdc_host_data_ = 0;
  reg_cdc_dma_addr_ = 0;
  reg_stopwatch_ = 0;
  stopwatch_sub_accum_ = 0;
  main_comm_flag_ = 0;
  sub_comm_flag_ = 0;
  comm_cmd_.fill(0);
  comm_stat_.fill(0);
  reg_int3_reload_ = 0;
  int3_sub_accum_ = 0;
  reg_irq_mask_ = 0;
  pending_irqs_ = 0;
  reg_font_color_ = 0;
  reg_font_bits_ = 0;
}

void GateArray::set_bios(std::span<const std::uint8_t> bios_bytes) {
  std::fill(bios_rom_.begin(), bios_rom_.end(), std::uint8_t{0});
  const std::size_t copy_n = std::min(bios_bytes.size(), bios_rom_.size());
  std::copy_n(bios_bytes.begin(), copy_n, bios_rom_.begin());
}

void GateArray::raise_sub_irq(std::uint8_t level) {
  if (level >= 1 && level <= 6) {
    pending_irqs_ |= static_cast<std::uint8_t>(1U << level);
  }
}

void GateArray::clear_sub_irq(std::uint8_t level) {
  if (level >= 1 && level <= 6) {
    pending_irqs_ &= static_cast<std::uint8_t>(~(1U << level));
  }
}

std::uint8_t GateArray::pending_sub_ipl() const noexcept {
  const std::uint8_t active =
      static_cast<std::uint8_t>(pending_irqs_ & irq_mask());
  for (int lvl = 6; lvl >= 1; --lvl) {
    if ((active & (1U << lvl)) != 0U) {
      return static_cast<std::uint8_t>(lvl);
    }
  }
  return 0;
}

void GateArray::tick_sub_cycles(std::uint32_t sub_cycles) {
  stopwatch_sub_accum_ += sub_cycles;
  while (stopwatch_sub_accum_ >= kStopwatchSubCycles) {
    stopwatch_sub_accum_ -= kStopwatchSubCycles;
    reg_stopwatch_ =
        static_cast<std::uint16_t>((reg_stopwatch_ + 1U) & 0x0FFFU);
  }

  if (reg_int3_reload_ != 0) {
    int3_sub_accum_ += sub_cycles;
    const std::uint32_t period =
        static_cast<std::uint32_t>(reg_int3_reload_) * kInt3SubCyclesPerTick;
    while (int3_sub_accum_ >= period) {
      int3_sub_accum_ -= period;
      raise_sub_irq(3);
    }
  } else {
    int3_sub_accum_ = 0;
  }
}

void GateArray::execute_cdc_dma(std::span<const std::uint16_t> words) {
  const auto dest = static_cast<CdcDeviceDest>((reg_cdc_mode_ >> 8) & 0x07U);
  std::uint32_t dst_addr = static_cast<std::uint32_t>(reg_cdc_dma_addr_) << 3;

  if (dest == CdcDeviceDest::PcmDma) {
    if (pcm_dma_sink_) {
      pcm_dma_sink_(dst_addr, words);
    }
    reg_cdc_dma_addr_ = static_cast<std::uint16_t>(
        reg_cdc_dma_addr_ +
        static_cast<std::uint16_t>((words.size() * 2 + 7) / 8));
    return;
  }

  if (dest == CdcDeviceDest::PrgRamDma) {
    for (const std::uint16_t w : words) {
      const std::uint32_t off = dst_addr & 0x07FFFEU;
      if (off >= prg_write_protect_end()) {
        write_be16(prg_ram_, off, w);
      }
      dst_addr += 2;
    }
    reg_cdc_dma_addr_ = static_cast<std::uint16_t>(dst_addr >> 3);
    return;
  }

  if (dest == CdcDeviceDest::WordRamDma) {
    const std::uint32_t bank_base =
        (word_ram_mode() == WordRamMode::Mode1M)
            ? (static_cast<std::uint32_t>(reg_mem_mode_ & 1U) * 0x20000U)
            : 0U;
    const std::uint32_t mask =
        (word_ram_mode() == WordRamMode::Mode1M) ? 0x1FFFEU : 0x3FFFEU;
    for (const std::uint16_t w : words) {
      const std::uint32_t off = bank_base + (dst_addr & mask);
      write_be16(word_ram_, off, w);
      dst_addr += 2;
    }
    reg_cdc_dma_addr_ = static_cast<std::uint16_t>(dst_addr >> 3);
  }
}

std::uint8_t GateArray::main_read8(std::uint32_t addr) const {
  const std::uint32_t a = addr & 0xFFFFFFU;
  if (a < kBiosSize) {
    if (a == 0x000072U && reg_hint_vector_ != 0xFFFFU) {
      return static_cast<std::uint8_t>(reg_hint_vector_ >> 8);
    }
    if (a == 0x000073U && reg_hint_vector_ != 0xFFFFU) {
      return static_cast<std::uint8_t>(reg_hint_vector_ & 0xFFU);
    }
    return bios_rom_[a];
  }
  if (a >= 0x020000U && a <= 0x03FFFFU) {
    if (!sub_halted()) {
      return 0xFFU;
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(prg_ram_bank()) * 0x20000U + (a & 0x1FFFFU);
    return prg_ram_[off];
  }
  if (a >= 0x200000U && a <= 0x23FFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M) {
      if (word_ram_assigned_to_sub()) {
        return 0xFFU;
      }
      return word_ram_[a & 0x3FFFFU];
    }
    const std::uint32_t main_bank = 1U - (reg_mem_mode_ & 1U);
    return word_ram_[main_bank * 0x20000U + (a & 0x1FFFFU)];
  }
  if (a >= 0xA12000U && a <= 0xA1202FU) {
    const std::uint16_t w = read_main_reg(a & 0x3EU);
    return (a & 1U) == 0 ? static_cast<std::uint8_t>(w >> 8)
                         : static_cast<std::uint8_t>(w & 0xFFU);
  }
  return 0xFFU;
}

std::uint16_t GateArray::main_read16(std::uint32_t addr) const {
  const std::uint32_t a = addr & 0xFFFFFEU;
  if (a < kBiosSize) {
    if (a == 0x000072U && reg_hint_vector_ != 0xFFFFU) {
      return reg_hint_vector_;
    }
    return read_be16(bios_rom_, a);
  }
  if (a >= 0x020000U && a <= 0x03FFFFU) {
    if (!sub_halted()) {
      return 0xFFFFU;
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(prg_ram_bank()) * 0x20000U + (a & 0x1FFFEU);
    return read_be16(prg_ram_, off);
  }
  if (a >= 0x200000U && a <= 0x23FFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M) {
      if (word_ram_assigned_to_sub()) {
        return 0xFFFFU;
      }
      return read_be16(word_ram_, a & 0x3FFFEU);
    }
    const std::uint32_t main_bank = 1U - (reg_mem_mode_ & 1U);
    return read_be16(word_ram_, main_bank * 0x20000U + (a & 0x1FFFEU));
  }
  if (a >= 0xA12000U && a <= 0xA1202FU) {
    return read_main_reg(a & 0x3EU);
  }
  return 0xFFFFU;
}

void GateArray::main_write8(std::uint32_t addr, std::uint8_t val) {
  const std::uint32_t a = addr & 0xFFFFFFU;
  if (a >= 0x020000U && a <= 0x03FFFFU) {
    if (!sub_halted()) {
      return;
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(prg_ram_bank()) * 0x20000U + (a & 0x1FFFFU);
    prg_ram_[off] = val;
    return;
  }
  if (a >= 0x200000U && a <= 0x23FFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M) {
      if (!word_ram_assigned_to_sub()) {
        word_ram_[a & 0x3FFFFU] = val;
      }
      return;
    }
    const std::uint32_t main_bank = 1U - (reg_mem_mode_ & 1U);
    word_ram_[main_bank * 0x20000U + (a & 0x1FFFFU)] = val;
    return;
  }
  if (a >= 0xA12000U && a <= 0xA1202FU) {
    const bool even = (a & 1U) == 0;
    const std::uint16_t w = even ? static_cast<std::uint16_t>(val) << 8 : val;
    const std::uint16_t mask = even ? 0xFF00U : 0x00FFU;
    write_main_reg(a & 0x3EU, w, mask);
  }
}

void GateArray::main_write16(std::uint32_t addr, std::uint16_t val) {
  const std::uint32_t a = addr & 0xFFFFFEU;
  if (a >= 0x020000U && a <= 0x03FFFFU) {
    if (!sub_halted()) {
      return;
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(prg_ram_bank()) * 0x20000U + (a & 0x1FFFEU);
    write_be16(prg_ram_, off, val);
    return;
  }
  if (a >= 0x200000U && a <= 0x23FFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M) {
      if (!word_ram_assigned_to_sub()) {
        write_be16(word_ram_, a & 0x3FFFEU, val);
      }
      return;
    }
    const std::uint32_t main_bank = 1U - (reg_mem_mode_ & 1U);
    write_be16(word_ram_, main_bank * 0x20000U + (a & 0x1FFFEU), val);
    return;
  }
  if (a >= 0xA12000U && a <= 0xA1202FU) {
    write_main_reg(a & 0x3EU, val, 0xFFFFU);
  }
}

std::uint8_t GateArray::sub_read8(std::uint32_t addr) const {
  const std::uint32_t a = addr & 0xFFFFFFU;
  if (a < kPrgRamSize) {
    return prg_ram_[a];
  }
  if (a >= 0x080000U && a <= 0x0BFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M && word_ram_assigned_to_sub()) {
      return word_ram_[a & 0x3FFFFU];
    }
    return 0xFFU;
  }
  if (a >= 0x0C0000U && a <= 0x0DFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode1M) {
      const std::uint32_t sub_bank = reg_mem_mode_ & 1U;
      return word_ram_[sub_bank * 0x20000U + (a & 0x1FFFFU)];
    }
    return 0xFFU;
  }
  if (a >= 0xFE0000U && a <= 0xFE3FFFU) {
    if ((a & 1U) != 0U && buram_read_) {
      return buram_read_(a & 0x3FFFU);
    }
    return 0xFFU;
  }
  if (a >= 0xFF0000U && a <= 0xFF3FFFU) {
    if ((a & 1U) != 0U && pcm_read_) {
      return pcm_read_(a & 0x3FFFU);
    }
    return 0xFFU;
  }
  if (a >= 0xFF8000U && a <= 0xFF807FU) {
    const std::uint16_t w = read_sub_reg(a & 0x7EU);
    return (a & 1U) == 0 ? static_cast<std::uint8_t>(w >> 8)
                         : static_cast<std::uint8_t>(w & 0xFFU);
  }
  return 0xFFU;
}

std::uint16_t GateArray::sub_read16(std::uint32_t addr) const {
  const std::uint32_t a = addr & 0xFFFFFEU;
  if (a < kPrgRamSize) {
    return read_be16(prg_ram_, a);
  }
  if (a >= 0x080000U && a <= 0x0BFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M && word_ram_assigned_to_sub()) {
      return read_be16(word_ram_, a & 0x3FFFEU);
    }
    return 0xFFFFU;
  }
  if (a >= 0x0C0000U && a <= 0x0DFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode1M) {
      const std::uint32_t sub_bank = reg_mem_mode_ & 1U;
      return read_be16(word_ram_, sub_bank * 0x20000U + (a & 0x1FFFEU));
    }
    return 0xFFFFU;
  }
  if (a >= 0xFE0000U && a <= 0xFE3FFFU) {
    return buram_read_ ? static_cast<std::uint16_t>(
                             0xFF00U | buram_read_((a + 1) & 0x3FFFU))
                       : 0xFFFFU;
  }
  if (a >= 0xFF0000U && a <= 0xFF3FFFU) {
    return pcm_read_ ? static_cast<std::uint16_t>(0xFF00U |
                                                  pcm_read_((a + 1) & 0x3FFFU))
                     : 0xFFFFU;
  }
  if (a >= 0xFF8000U && a <= 0xFF807FU) {
    return read_sub_reg(a & 0x7EU);
  }
  return 0xFFFFU;
}

void GateArray::sub_write8(std::uint32_t addr, std::uint8_t val) {
  const std::uint32_t a = addr & 0xFFFFFFU;
  if (a < kPrgRamSize) {
    if (a >= prg_write_protect_end()) {
      prg_ram_[a] = val;
    }
    return;
  }
  if (a >= 0x080000U && a <= 0x0BFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M && word_ram_assigned_to_sub()) {
      word_ram_[a & 0x3FFFFU] = val;
    }
    return;
  }
  if (a >= 0x0C0000U && a <= 0x0DFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode1M) {
      const std::uint32_t sub_bank = reg_mem_mode_ & 1U;
      word_ram_[sub_bank * 0x20000U + (a & 0x1FFFFU)] = val;
    }
    return;
  }
  if (a >= 0xFE0000U && a <= 0xFE3FFFU) {
    if ((a & 1U) != 0U && buram_write_) {
      buram_write_(a & 0x3FFFU, val);
    }
    return;
  }
  if (a >= 0xFF0000U && a <= 0xFF3FFFU) {
    if ((a & 1U) != 0U && pcm_write_) {
      pcm_write_(a & 0x3FFFU, val);
    }
    return;
  }
  if (a >= 0xFF8000U && a <= 0xFF807FU) {
    const bool even = (a & 1U) == 0;
    const std::uint16_t w = even ? static_cast<std::uint16_t>(val) << 8 : val;
    const std::uint16_t mask = even ? 0xFF00U : 0x00FFU;
    write_sub_reg(a & 0x7EU, w, mask);
  }
}

void GateArray::sub_write16(std::uint32_t addr, std::uint16_t val) {
  const std::uint32_t a = addr & 0xFFFFFEU;
  if (a < kPrgRamSize) {
    if (a >= prg_write_protect_end()) {
      write_be16(prg_ram_, a, val);
    }
    return;
  }
  if (a >= 0x080000U && a <= 0x0BFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode2M && word_ram_assigned_to_sub()) {
      write_be16(word_ram_, a & 0x3FFFEU, val);
    }
    return;
  }
  if (a >= 0x0C0000U && a <= 0x0DFFFFU) {
    if (word_ram_mode() == WordRamMode::Mode1M) {
      const std::uint32_t sub_bank = reg_mem_mode_ & 1U;
      write_be16(word_ram_, sub_bank * 0x20000U + (a & 0x1FFFEU), val);
    }
    return;
  }
  if (a >= 0xFE0000U && a <= 0xFE3FFFU) {
    if (buram_write_) {
      buram_write_((a + 1) & 0x3FFFU, static_cast<std::uint8_t>(val & 0xFFU));
    }
    return;
  }
  if (a >= 0xFF0000U && a <= 0xFF3FFFU) {
    if (pcm_write_) {
      pcm_write_((a + 1) & 0x3FFFU, static_cast<std::uint8_t>(val & 0xFFU));
    }
    return;
  }
  if (a >= 0xFF8000U && a <= 0xFF807FU) {
    write_sub_reg(a & 0x7EU, val, 0xFFFFU);
  }
}

std::uint16_t GateArray::read_main_reg(std::uint32_t reg_off) const {
  switch (reg_off) {
  case 0x00:
    return static_cast<std::uint16_t>(
        (reg_reset_ & 0x0003U) | ((reg_irq_mask_ & 0x0004U) ? 0x8000U : 0U) |
        ((pending_irqs_ & 0x04U) ? 0x0100U : 0U));
  case 0x02:
    return reg_mem_mode_;
  case 0x04:
    return reg_cdc_mode_;
  case 0x06:
    return reg_hint_vector_;
  case 0x08:
    return reg_cdc_host_data_;
  case 0x0C:
    return reg_stopwatch_;
  case 0x0E:
    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(main_comm_flag_) << 8) | sub_comm_flag_);
  default:
    if (reg_off >= 0x10 && reg_off <= 0x1E) {
      return comm_cmd_[(reg_off - 0x10) >> 1];
    }
    if (reg_off >= 0x20 && reg_off <= 0x2E) {
      return comm_stat_[(reg_off - 0x20) >> 1];
    }
    return 0;
  }
}

void GateArray::write_main_reg(std::uint32_t reg_off, std::uint16_t val,
                               std::uint16_t mask) {
  switch (reg_off) {
  case 0x00:
    if (mask & 0x00FFU) {
      reg_reset_ =
          static_cast<std::uint16_t>((reg_reset_ & 0xFF00U) | (val & 0x0003U));
    }
    if ((mask & 0xFF00U) && (val & 0x0100U)) {
      raise_sub_irq(2);
    }
    break;
  case 0x02: {
    const std::uint16_t merged =
        static_cast<std::uint16_t>((reg_mem_mode_ & ~mask) | (val & mask));
    reg_mem_mode_ = static_cast<std::uint16_t>((merged & 0xFFC0U) |
                                               (reg_mem_mode_ & 0x0007U));
    if ((mask & 0x0002U) && (val & 0x0002U)) {
      // Main sets DMNA: hand Word-RAM to Sub in 2M mode, or request swap.
      reg_mem_mode_ =
          static_cast<std::uint16_t>((reg_mem_mode_ & ~0x0003U) | 0x0002U);
    }
    break;
  }
  case 0x06:
    reg_hint_vector_ =
        static_cast<std::uint16_t>((reg_hint_vector_ & ~mask) | (val & mask));
    break;
  case 0x0E:
    if (mask & 0xFF00U) {
      main_comm_flag_ = static_cast<std::uint8_t>(val >> 8);
    }
    break;
  default:
    if (reg_off >= 0x10 && reg_off <= 0x1E) {
      const std::size_t idx = (reg_off - 0x10) >> 1;
      comm_cmd_[idx] =
          static_cast<std::uint16_t>((comm_cmd_[idx] & ~mask) | (val & mask));
    }
    break;
  }
}

std::uint16_t GateArray::read_sub_reg(std::uint32_t reg_off) const {
  switch (reg_off) {
  case 0x00:
    return static_cast<std::uint16_t>((reg_reset_ & 0xFF00U) | 0x0001U);
  case 0x02:
    return static_cast<std::uint16_t>(reg_mem_mode_ & 0x001FU);
  case 0x04:
    return reg_cdc_mode_;
  case 0x08:
    return reg_cdc_host_data_;
  case 0x0A:
    return reg_cdc_dma_addr_;
  case 0x0C:
    return reg_stopwatch_;
  case 0x0E:
    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(main_comm_flag_) << 8) | sub_comm_flag_);
  case 0x30:
    return reg_int3_reload_;
  case 0x32:
    return reg_irq_mask_;
  case 0x4C:
    return reg_font_color_;
  case 0x4E:
    return reg_font_bits_;
  default:
    if (reg_off >= 0x10 && reg_off <= 0x1E) {
      return comm_cmd_[(reg_off - 0x10) >> 1];
    }
    if (reg_off >= 0x20 && reg_off <= 0x2E) {
      return comm_stat_[(reg_off - 0x20) >> 1];
    }
    if (reg_off >= 0x34 && reg_off <= 0x4A && cdd_read_) {
      return cdd_read_(reg_off);
    }
    if (reg_off >= 0x50 && reg_off <= 0x56) {
      const std::uint8_t fg =
          static_cast<std::uint8_t>((reg_font_color_ >> 4) & 0x0FU);
      const std::uint8_t bg =
          static_cast<std::uint8_t>(reg_font_color_ & 0x0FU);
      const int nibble_shift =
          static_cast<int>((3 - ((reg_off - 0x50) >> 1)) * 4);
      const std::uint8_t bits =
          static_cast<std::uint8_t>((reg_font_bits_ >> nibble_shift) & 0x0FU);
      std::uint16_t out = 0;
      for (int b = 0; b < 4; ++b) {
        const std::uint8_t col = ((bits >> (3 - b)) & 1U) ? fg : bg;
        out = static_cast<std::uint16_t>((out << 4) | col);
      }
      return out;
    }
    return 0;
  }
}

void GateArray::write_sub_reg(std::uint32_t reg_off, std::uint16_t val,
                              std::uint16_t mask) {
  switch (reg_off) {
  case 0x00:
    if ((mask & 0x00FFU) && (val & 0x0001U) == 0U) {
      // Sub-CPU reset request bit (self-clearing in hardware; ignored here).
    }
    reg_reset_ =
        static_cast<std::uint16_t>((reg_reset_ & 0x00FFU) | (val & 0x0300U));
    break;
  case 0x02: {
    const std::uint16_t prev_bank = reg_mem_mode_ & 1U;
    const std::uint16_t low =
        static_cast<std::uint16_t>((reg_mem_mode_ & ~mask) | (val & mask));
    reg_mem_mode_ = static_cast<std::uint16_t>((reg_mem_mode_ & 0xFFC0U) |
                                               (low & 0x001CU) | prev_bank);
    if ((mask & 0x0001U) && (val & 0x0001U)) {
      // Sub sets RET: return Word-RAM to Main (2M) or swap 1M banks.
      if (word_ram_mode() == WordRamMode::Mode2M) {
        reg_mem_mode_ =
            static_cast<std::uint16_t>((reg_mem_mode_ & ~0x0003U) | 0x0001U);
      } else {
        const std::uint16_t flipped =
            static_cast<std::uint16_t>(prev_bank ^ 1U);
        reg_mem_mode_ =
            static_cast<std::uint16_t>((reg_mem_mode_ & ~0x0003U) | flipped);
      }
    }
    break;
  }
  case 0x04:
    reg_cdc_mode_ =
        static_cast<std::uint16_t>((reg_cdc_mode_ & ~mask) | (val & mask));
    break;
  case 0x0A:
    reg_cdc_dma_addr_ =
        static_cast<std::uint16_t>((reg_cdc_dma_addr_ & ~mask) | (val & mask));
    break;
  case 0x0C:
    reg_stopwatch_ = 0;
    stopwatch_sub_accum_ = 0;
    break;
  case 0x0E:
    if (mask & 0x00FFU) {
      sub_comm_flag_ = static_cast<std::uint8_t>(val & 0xFFU);
    }
    break;
  case 0x30:
    if (mask & 0x00FFU) {
      reg_int3_reload_ = static_cast<std::uint8_t>(val & 0xFFU);
      int3_sub_accum_ = 0;
    }
    break;
  case 0x32:
    reg_irq_mask_ =
        static_cast<std::uint16_t>((reg_irq_mask_ & ~mask) | (val & mask));
    break;
  case 0x4C:
    reg_font_color_ =
        static_cast<std::uint16_t>((reg_font_color_ & ~mask) | (val & mask));
    break;
  case 0x4E:
    reg_font_bits_ =
        static_cast<std::uint16_t>((reg_font_bits_ & ~mask) | (val & mask));
    break;
  default:
    if (reg_off >= 0x20 && reg_off <= 0x2E) {
      const std::size_t idx = (reg_off - 0x20) >> 1;
      comm_stat_[idx] =
          static_cast<std::uint16_t>((comm_stat_[idx] & ~mask) | (val & mask));
    } else if (reg_off >= 0x34 && reg_off <= 0x4A && cdd_write_) {
      cdd_write_(reg_off, val);
    }
    break;
  }
}

void GateArray::save(md::StateWriter &w) const {
  w.bytes(prg_ram_);
  w.bytes(word_ram_);
  w.u16(reg_reset_);
  w.u16(reg_mem_mode_);
  w.u16(reg_cdc_mode_);
  w.u16(reg_hint_vector_);
  w.u16(reg_cdc_host_data_);
  w.u16(reg_cdc_dma_addr_);
  w.u16(reg_stopwatch_);
  w.u32(stopwatch_sub_accum_);
  w.u8(main_comm_flag_);
  w.u8(sub_comm_flag_);
  for (const auto v : comm_cmd_)
    w.u16(v);
  for (const auto v : comm_stat_)
    w.u16(v);
  w.u8(reg_int3_reload_);
  w.u32(int3_sub_accum_);
  w.u16(reg_irq_mask_);
  w.u8(pending_irqs_);
  w.u16(reg_font_color_);
  w.u16(reg_font_bits_);
}

void GateArray::load(md::StateReader &r) {
  r.bytes(prg_ram_);
  r.bytes(word_ram_);
  reg_reset_ = r.u16();
  reg_mem_mode_ = r.u16();
  reg_cdc_mode_ = r.u16();
  reg_hint_vector_ = r.u16();
  reg_cdc_host_data_ = r.u16();
  reg_cdc_dma_addr_ = r.u16();
  reg_stopwatch_ = r.u16();
  stopwatch_sub_accum_ = r.u32();
  main_comm_flag_ = r.u8();
  sub_comm_flag_ = r.u8();
  for (auto &v : comm_cmd_)
    v = r.u16();
  for (auto &v : comm_stat_)
    v = r.u16();
  reg_int3_reload_ = r.u8();
  int3_sub_accum_ = r.u32();
  reg_irq_mask_ = r.u16();
  pending_irqs_ = r.u8();
  reg_font_color_ = r.u16();
  reg_font_bits_ = r.u16();
}

} // namespace tessera::mcd
