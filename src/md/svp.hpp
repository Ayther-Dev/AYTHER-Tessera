#pragma once

#include "md/state_io.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::md {

/// Samsung SSP1601 coprocessor (SVP) used by Virtua Racing (spec 008, TP-501.3).
class Svp {
public:
  static constexpr std::size_t kIramWords = 1024;   // 2 KiB
  static constexpr std::size_t kDramWords = 65536;  // 128 KiB
  static constexpr std::size_t kRamBankWords = 256; // 512 B each (RAM0, RAM1)

  Svp() = default;

  void init(std::span<const std::uint8_t> rom);
  void reset();

  [[nodiscard]] bool present() const noexcept { return present_; }
  [[nodiscard]] bool halted() const noexcept { return (status_ & 0x0001U) != 0U; }

  /// Executes `cycles` of the SSP1601 DSP (~23 MHz).
  void run_cycles(int cycles);

  // 68000 bus interface:
  // - $300000-$31FFFF: DRAM direct access
  // - $390000-$39FFFF: Cell/polygon tile translation view for VDP DMA
  // - $A15000-$A1500F: Command/status registers (XST, PMAR, status)
  [[nodiscard]] std::uint16_t read16(std::uint32_t address) const noexcept;
  void write16(std::uint32_t address, std::uint16_t value) noexcept;

  // Direct memory/register helpers for tests and diagnostics.
  [[nodiscard]] std::span<std::uint16_t> iram_mut() noexcept { return iram_; }
  [[nodiscard]] std::span<const std::uint16_t> dram() const noexcept {
    return dram_;
  }
  [[nodiscard]] std::span<std::uint16_t> dram_mut() noexcept { return dram_; }
  [[nodiscard]] std::uint16_t pc() const noexcept { return pc_; }
  [[nodiscard]] std::uint32_t acc() const noexcept { return acc_; }
  [[nodiscard]] std::uint16_t xst() const noexcept { return xst_; }
  [[nodiscard]] std::uint16_t status() const noexcept { return status_; }

  void save(StateWriter &w) const;
  void load(StateReader &r);

private:
  std::uint16_t fetch_code(std::uint16_t addr) const noexcept;
  std::uint16_t read_reg(std::uint8_t idx) noexcept;
  void write_reg(std::uint8_t idx, std::uint16_t val) noexcept;
  std::uint16_t read_ram_ptr(std::uint8_t mod_bits) noexcept;
  void write_ram_ptr(std::uint8_t mod_bits, std::uint16_t val) noexcept;
  void step_one();
  void update_flags(std::uint32_t val) noexcept;
  bool cond_true(std::uint8_t cond, bool inv) const noexcept;

  bool present_{false};
  std::span<const std::uint8_t> rom_;

  std::array<std::uint16_t, kIramWords> iram_{};
  std::array<std::uint16_t, kDramWords> dram_{};
  std::array<std::uint16_t, kRamBankWords> ram0_{};
  std::array<std::uint16_t, kRamBankWords> ram1_{};

  std::uint16_t pc_{0x0400}; // $0400..$FFFF maps into cart ROM; <$0400 is IRAM
  std::uint16_t x_{0};
  std::uint16_t y_{0};
  std::uint32_t acc_{0};     // 32-bit accumulator: A = acc >> 16, AL = acc & 0xFFFF
  std::uint32_t prod_{0};    // 32-bit multiplier product P = X * Y
  std::uint16_t st_{0};      // Status / flags (Z, N, C, V, RPL, etc.)
  std::array<std::uint16_t, 6> stack_{};
  std::uint8_t sp_{0};
  std::array<std::uint8_t, 8> r_{}; // r0..r2 (RAM0), r4..r6 (RAM1)

  // External host / PM registers
  std::uint16_t xst_{0};
  std::uint16_t status_{0};
  std::uint32_t pmc_addr_{0};
  std::uint16_t pmc_mode_{0};
  bool pmc_pending_{false};
};

} // namespace tessera::md
