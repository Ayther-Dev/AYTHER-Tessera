#pragma once

#include "md/state_io.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace tessera::mcd {

class BuRam {
public:
  static constexpr std::size_t kInternalSize = 8192;          // 8 KiB
  static constexpr std::size_t kDefaultCartSize = 128 * 1024; // 128 KiB

  explicit BuRam(std::size_t cart_size = 0);

  void reset();
  void format_internal();

  // Internal BuRAM ($FE0000-$FE3FFF odd bytes).
  [[nodiscard]] std::uint8_t read_internal(std::uint32_t offset) const;
  void write_internal(std::uint32_t offset, std::uint8_t val);

  // Backup RAM Cartridge ($400000-$7FFFFF on Main-68k).
  [[nodiscard]] bool has_cart() const noexcept { return !cart_ram_.empty(); }
  [[nodiscard]] std::uint8_t read_cart(std::uint32_t addr) const;
  void write_cart(std::uint32_t addr, std::uint8_t val);
  void set_cart_write_protect(bool wp) noexcept { cart_write_protect_ = wp; }
  [[nodiscard]] bool cart_write_protect() const noexcept {
    return cart_write_protect_;
  }

  // Byte-compatible access for .brm / persistent memory exchange with gpgx.
  [[nodiscard]] std::span<const std::uint8_t> internal_bytes() const noexcept {
    return internal_ram_;
  }
  [[nodiscard]] std::span<std::uint8_t> internal_bytes_mut() noexcept {
    return internal_ram_;
  }
  void load_internal_bytes(std::span<const std::uint8_t> bytes);

  [[nodiscard]] std::span<const std::uint8_t> cart_bytes() const noexcept {
    return cart_ram_;
  }
  void load_cart_bytes(std::span<const std::uint8_t> bytes);

  [[nodiscard]] bool dirty() const noexcept { return dirty_; }
  void clear_dirty() noexcept { dirty_ = false; }

  // Atomic file persistence (.tmp + rename).
  [[nodiscard]] bool load_atomic(const std::filesystem::path &path);
  [[nodiscard]] bool save_atomic(const std::filesystem::path &path) const;

  void save(md::StateWriter &w) const;
  void load(md::StateReader &r);

private:
  std::vector<std::uint8_t> internal_ram_;
  std::vector<std::uint8_t> cart_ram_;
  bool cart_write_protect_{true};
  bool dirty_{false};
};

} // namespace tessera::mcd
