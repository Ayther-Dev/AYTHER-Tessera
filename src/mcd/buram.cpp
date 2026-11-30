#include "mcd/buram.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <system_error>

namespace tessera::mcd {

BuRam::BuRam(std::size_t cart_size)
    : internal_ram_(kInternalSize, 0), cart_ram_(cart_size, 0) {
  format_internal();
}

void BuRam::reset() {
  cart_write_protect_ = true;
}

void BuRam::format_internal() {
  std::fill(internal_ram_.begin(), internal_ram_.end(), std::uint8_t{0});
  // Standard Sega CD internal Backup RAM footer ($1FC0..$1FFF) for 8 KiB.
  static constexpr std::array<std::uint8_t, 64> kFooter = {
      0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F,
      0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x7D, 0x00, 0x7D, 0x00, 0x7D,
      0x00, 0x7D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 'S',
      'E',  'G',  'A',  '_',  'C',  'D',  '_',  'R',  'O',  'M',  0x00,
      0x01, 0x00, 0x00, 0x00, 'R',  'A',  'M',  '_',  'C',  'A',  'R',
      'T',  0x00, 0x01, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00};
  std::copy(kFooter.begin(), kFooter.end(),
            internal_ram_.begin() + (kInternalSize - kFooter.size()));
  dirty_ = false;
}

std::uint8_t BuRam::read_internal(std::uint32_t offset) const {
  const std::size_t idx = (offset >> 1) & (kInternalSize - 1U);
  return internal_ram_[idx];
}

void BuRam::write_internal(std::uint32_t offset, std::uint8_t val) {
  const std::size_t idx = (offset >> 1) & (kInternalSize - 1U);
  if (internal_ram_[idx] != val) {
    internal_ram_[idx] = val;
    dirty_ = true;
  }
}

std::uint8_t BuRam::read_cart(std::uint32_t addr) const {
  if (cart_ram_.empty()) {
    return 0xFFU;
  }
  if ((addr & 0xFFFFFFU) == 0x7FFFFFU) {
    return cart_write_protect_ ? 0x00U : 0x01U;
  }
  const std::size_t idx = ((addr >> 1) & (cart_ram_.size() - 1U));
  return cart_ram_[idx];
}

void BuRam::write_cart(std::uint32_t addr, std::uint8_t val) {
  if (cart_ram_.empty()) {
    return;
  }
  if ((addr & 0xFFFFFFU) == 0x7FFFFFU) {
    cart_write_protect_ = ((val & 0x01U) == 0U);
    return;
  }
  if (cart_write_protect_) {
    return;
  }
  const std::size_t idx = ((addr >> 1) & (cart_ram_.size() - 1U));
  if (cart_ram_[idx] != val) {
    cart_ram_[idx] = val;
    dirty_ = true;
  }
}

void BuRam::load_internal_bytes(std::span<const std::uint8_t> bytes) {
  if (bytes.empty()) {
    format_internal();
    return;
  }
  const std::size_t n = std::min(bytes.size(), internal_ram_.size());
  std::copy_n(bytes.begin(), n, internal_ram_.begin());
  dirty_ = false;
}

void BuRam::load_cart_bytes(std::span<const std::uint8_t> bytes) {
  if (cart_ram_.empty() || bytes.empty()) {
    return;
  }
  const std::size_t n = std::min(bytes.size(), cart_ram_.size());
  std::copy_n(bytes.begin(), n, cart_ram_.begin());
  dirty_ = false;
}

bool BuRam::load_atomic(const std::filesystem::path &path) {
  if (path.empty() || !std::filesystem::exists(path)) {
    return false;
  }
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f) {
    return false;
  }
  const std::streamoff sz = f.tellg();
  if (sz < static_cast<std::streamoff>(kInternalSize)) {
    return false;
  }
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
  f.seekg(0, std::ios::beg);
  if (!f.read(reinterpret_cast<char *>(buf.data()), sz)) {
    return false;
  }
  load_internal_bytes(std::span<const std::uint8_t>(buf).first(kInternalSize));
  if (!cart_ram_.empty() && buf.size() > kInternalSize) {
    load_cart_bytes(std::span<const std::uint8_t>(buf).subspan(kInternalSize));
  }
  return true;
}

bool BuRam::save_atomic(const std::filesystem::path &path) const {
  if (path.empty()) {
    return false;
  }
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  auto tmp = path;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) {
      return false;
    }
    f.write(reinterpret_cast<const char *>(internal_ram_.data()),
            static_cast<std::streamsize>(internal_ram_.size()));
    if (!cart_ram_.empty()) {
      f.write(reinterpret_cast<const char *>(cart_ram_.data()),
              static_cast<std::streamsize>(cart_ram_.size()));
    }
    f.flush();
    if (!f) {
      std::filesystem::remove(tmp, ec);
      return false;
    }
  }
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    return false;
  }
  return true;
}

void BuRam::save(md::StateWriter &w) const {
  w.bytes(internal_ram_);
  w.u32(static_cast<std::uint32_t>(cart_ram_.size()));
  if (!cart_ram_.empty()) {
    w.bytes(cart_ram_);
  }
  w.boolean(cart_write_protect_);
}

void BuRam::load(md::StateReader &r) {
  r.bytes(internal_ram_);
  const std::uint32_t cart_sz = r.u32();
  cart_ram_.resize(cart_sz);
  if (cart_sz > 0) {
    r.bytes(cart_ram_);
  }
  cart_write_protect_ = r.boolean();
}

} // namespace tessera::mcd
