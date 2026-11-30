#pragma once

#include "md/state_io.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace tessera::mcd {

enum class WordRamMode : std::uint8_t {
  Mode2M = 0,
  Mode1M = 1,
};

enum class CdcDeviceDest : std::uint8_t {
  MainRead = 2,
  SubRead = 3,
  PcmDma = 4,
  PrgRamDma = 5,
  WordRamDma = 7,
};

class GateArray {
public:
  static constexpr std::size_t kBiosSize = 128 * 1024;
  static constexpr std::size_t kPrgRamSize = 512 * 1024;
  static constexpr std::size_t kWordRamSize = 256 * 1024;
  static constexpr std::uint32_t kSubCpuHz = 12'500'000U;

  GateArray();

  void reset();
  void set_bios(std::span<const std::uint8_t> bios_bytes);

  // External subsystem hooks (wired by McdSystem in TP-401.4/5/6).
  using ByteReadFn = std::function<std::uint8_t(std::uint32_t)>;
  using ByteWriteFn = std::function<void(std::uint32_t, std::uint8_t)>;
  using WordReadFn = std::function<std::uint16_t(std::uint32_t)>;
  using WordWriteFn = std::function<void(std::uint32_t, std::uint16_t)>;
  using DmaSinkFn = std::function<void(std::uint32_t dst_addr,
                                       std::span<const std::uint16_t> words)>;

  void set_pcm_hooks(ByteReadFn rd, ByteWriteFn wr) {
    pcm_read_ = std::move(rd);
    pcm_write_ = std::move(wr);
  }
  void set_buram_hooks(ByteReadFn rd, ByteWriteFn wr) {
    buram_read_ = std::move(rd);
    buram_write_ = std::move(wr);
  }
  void set_pcm_dma_sink(DmaSinkFn fn) { pcm_dma_sink_ = std::move(fn); }
  void set_cdd_hooks(WordReadFn rd, WordWriteFn wr) {
    cdd_read_ = std::move(rd);
    cdd_write_ = std::move(wr);
  }

  // Main-CPU memory & register access.
  [[nodiscard]] std::uint8_t main_read8(std::uint32_t addr) const;
  [[nodiscard]] std::uint16_t main_read16(std::uint32_t addr) const;
  void main_write8(std::uint32_t addr, std::uint8_t val);
  void main_write16(std::uint32_t addr, std::uint16_t val);

  // Sub-CPU memory & register access.
  [[nodiscard]] std::uint8_t sub_read8(std::uint32_t addr) const;
  [[nodiscard]] std::uint16_t sub_read16(std::uint32_t addr) const;
  void sub_write8(std::uint32_t addr, std::uint8_t val);
  void sub_write16(std::uint32_t addr, std::uint16_t val);

  // Clocking: advances stopwatch and INT3 timer by `sub_cycles` at 12.5 MHz.
  void tick_sub_cycles(std::uint32_t sub_cycles);

  // Sub-CPU control signals.
  [[nodiscard]] bool sub_reset_asserted() const noexcept {
    return (reg_reset_ & 0x0001U) == 0;
  }
  [[nodiscard]] bool sub_bus_requested() const noexcept {
    return (reg_reset_ & 0x0002U) != 0;
  }
  [[nodiscard]] bool sub_halted() const noexcept {
    return sub_reset_asserted() || sub_bus_requested();
  }

  // Interrupts (levels 1..6 on Sub-68000).
  void raise_sub_irq(std::uint8_t level);
  void clear_sub_irq(std::uint8_t level);
  [[nodiscard]] std::uint8_t pending_sub_ipl() const noexcept;
  [[nodiscard]] std::uint8_t irq_mask() const noexcept {
    return static_cast<std::uint8_t>(reg_irq_mask_ & 0x007EU);
  }

  // Word-RAM & Memory Mode queries.
  [[nodiscard]] WordRamMode word_ram_mode() const noexcept {
    return (reg_mem_mode_ & 0x0004U) != 0 ? WordRamMode::Mode1M
                                          : WordRamMode::Mode2M;
  }
  [[nodiscard]] bool word_ram_assigned_to_sub() const noexcept {
    return (reg_mem_mode_ & 0x0001U) == 0;
  }
  [[nodiscard]] std::uint8_t prg_ram_bank() const noexcept {
    return static_cast<std::uint8_t>((reg_mem_mode_ >> 6) & 0x03U);
  }
  [[nodiscard]] std::uint32_t prg_write_protect_end() const noexcept {
    return static_cast<std::uint32_t>((reg_mem_mode_ >> 8) & 0xFFU) * 0x200U;
  }

  // CDC DMA execution: transfers `words` from CDC buffer to target
  // destination configured in `$FF8004` (`PcmDma`, `PrgRamDma`, `WordRamDma`).
  void execute_cdc_dma(std::span<const std::uint16_t> words);

  // Direct memory inspection for tests / DMA / savestate.
  [[nodiscard]] std::span<const std::uint8_t> prg_ram() const noexcept {
    return prg_ram_;
  }
  [[nodiscard]] std::span<std::uint8_t> prg_ram_mut() noexcept {
    return prg_ram_;
  }
  [[nodiscard]] std::span<const std::uint8_t> word_ram() const noexcept {
    return word_ram_;
  }
  [[nodiscard]] std::span<std::uint8_t> word_ram_mut() noexcept {
    return word_ram_;
  }
  [[nodiscard]] std::uint16_t main_comm_cmd(std::size_t idx) const noexcept {
    return comm_cmd_[idx & 7U];
  }
  [[nodiscard]] std::uint16_t sub_comm_stat(std::size_t idx) const noexcept {
    return comm_stat_[idx & 7U];
  }

  void save(md::StateWriter &w) const;
  void load(md::StateReader &r);

private:
  std::uint16_t read_main_reg(std::uint32_t reg_off) const;
  void write_main_reg(std::uint32_t reg_off, std::uint16_t val,
                      std::uint16_t mask);
  std::uint16_t read_sub_reg(std::uint32_t reg_off) const;
  void write_sub_reg(std::uint32_t reg_off, std::uint16_t val,
                     std::uint16_t mask);

  std::vector<std::uint8_t> bios_rom_;
  std::vector<std::uint8_t> prg_ram_;
  std::vector<std::uint8_t> word_ram_;

  std::uint16_t reg_reset_{0x0002};    // SBRQ=1, SRES=0 at power-on
  std::uint16_t reg_mem_mode_{0x0001}; // RET=1 (Main owns Word-RAM in 2M)
  std::uint16_t reg_cdc_mode_{0};
  std::uint16_t reg_hint_vector_{0xFFFF};
  std::uint16_t reg_cdc_host_data_{0};
  std::uint16_t reg_cdc_dma_addr_{0};
  std::uint16_t reg_stopwatch_{0};
  std::uint32_t stopwatch_sub_accum_{0};

  std::uint8_t main_comm_flag_{0};
  std::uint8_t sub_comm_flag_{0};
  std::array<std::uint16_t, 8> comm_cmd_{};
  std::array<std::uint16_t, 8> comm_stat_{};

  std::uint8_t reg_int3_reload_{0};
  std::uint32_t int3_sub_accum_{0};
  std::uint16_t reg_irq_mask_{0};
  std::uint8_t pending_irqs_{0}; // bits 1..6

  std::uint16_t reg_font_color_{0};
  std::uint16_t reg_font_bits_{0};

  ByteReadFn pcm_read_;
  ByteWriteFn pcm_write_;
  ByteReadFn buram_read_;
  ByteWriteFn buram_write_;
  DmaSinkFn pcm_dma_sink_;
  WordReadFn cdd_read_;
  WordWriteFn cdd_write_;
};

} // namespace tessera::mcd
