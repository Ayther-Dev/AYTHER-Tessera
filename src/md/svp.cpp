#include "md/svp.hpp"

#include <algorithm>

namespace tessera::md {

void Svp::init(std::span<const std::uint8_t> rom) {
  present_ = true;
  rom_ = rom;
  reset();
}

void Svp::reset() {
  iram_.fill(0);
  dram_.fill(0);
  ram0_.fill(0);
  ram1_.fill(0);
  pc_ = 0x0400;
  x_ = 0;
  y_ = 0;
  acc_ = 0;
  prod_ = 0;
  st_ = 0;
  stack_.fill(0);
  sp_ = 0;
  r_.fill(0);
  xst_ = 0;
  status_ = 0;
  pmc_addr_ = 0;
  pmc_mode_ = 0;
  pmc_pending_ = false;
}

std::uint16_t Svp::fetch_code(std::uint16_t addr) const noexcept {
  if (addr < kIramWords) {
    return iram_[addr];
  }
  const std::size_t byte_off = static_cast<std::size_t>(addr) * 2U;
  if (byte_off + 1U < rom_.size()) {
    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(rom_[byte_off]) << 8) |
        rom_[byte_off + 1U]);
  }
  return 0;
}

void Svp::update_flags(std::uint32_t val) noexcept {
  st_ &= static_cast<std::uint16_t>(~0x000FU);
  if ((val & 0xFFFF0000U) == 0U) {
    st_ |= 0x0001U; // Z
  }
  if ((val & 0x80000000U) != 0U) {
    st_ |= 0x0002U; // N
  }
}

bool Svp::cond_true(std::uint8_t cond, bool inv) const noexcept {
  bool res = true;
  switch (cond & 0x0FU) {
  case 0x0: // always
    res = true;
    break;
  case 0x5: // Z
    res = (st_ & 0x0001U) != 0U;
    break;
  case 0x7: // N
    res = (st_ & 0x0002U) != 0U;
    break;
  default:
    res = true;
    break;
  }
  return inv ? !res : res;
}

std::uint16_t Svp::read_reg(std::uint8_t idx) noexcept {
  switch (idx & 0x0FU) {
  case 0x0:
    return 0xFFFFU;
  case 0x1:
    return x_;
  case 0x2:
    return y_;
  case 0x3:
    return static_cast<std::uint16_t>(acc_ >> 16);
  case 0x4:
    return st_;
  case 0x5:
    if (sp_ > 0) {
      --sp_;
    }
    return stack_[sp_ % stack_.size()];
  case 0x6:
    return pc_;
  case 0x7:
    return static_cast<std::uint16_t>(prod_ >> 16);
  case 0x8:
  case 0x9:
  case 0xA:
  case 0xB:
  case 0xC: { // PM0..PM4
    const std::uint32_t addr = pmc_addr_++;
    if (addr < kDramWords) {
      return dram_[addr];
    }
    return fetch_code(static_cast<std::uint16_t>(addr));
  }
  case 0xD: // XST
    return xst_;
  case 0xE: // PMC
    return static_cast<std::uint16_t>(pmc_addr_ & 0xFFFFU);
  case 0xF: // AL
    return static_cast<std::uint16_t>(acc_ & 0xFFFFU);
  default:
    return 0;
  }
}

void Svp::write_reg(std::uint8_t idx, std::uint16_t val) noexcept {
  switch (idx & 0x0FU) {
  case 0x1:
    x_ = val;
    prod_ = static_cast<std::uint32_t>(
        static_cast<std::int32_t>(static_cast<std::int16_t>(x_)) *
        static_cast<std::int32_t>(static_cast<std::int16_t>(y_)) * 2);
    break;
  case 0x2:
    y_ = val;
    prod_ = static_cast<std::uint32_t>(
        static_cast<std::int32_t>(static_cast<std::int16_t>(x_)) *
        static_cast<std::int32_t>(static_cast<std::int16_t>(y_)) * 2);
    break;
  case 0x3:
    acc_ = (acc_ & 0x0000FFFFU) | (static_cast<std::uint32_t>(val) << 16);
    break;
  case 0x4:
    st_ = val;
    break;
  case 0x5:
    stack_[sp_ % stack_.size()] = val;
    if (sp_ < stack_.size()) {
      ++sp_;
    }
    break;
  case 0x6:
    pc_ = val;
    break;
  case 0x8:
  case 0x9:
  case 0xA:
  case 0xB:
  case 0xC: { // PM0..PM4 write to DRAM
    const std::uint32_t addr = pmc_addr_++ & (kDramWords - 1U);
    dram_[addr] = val;
    break;
  }
  case 0xD: // XST
    xst_ = val;
    status_ |= 0x0002U; // Signal data ready for 68k
    break;
  case 0xE: // PMC
    if (!pmc_pending_) {
      pmc_addr_ = (pmc_addr_ & 0xFFFF0000U) | val;
      pmc_pending_ = true;
    } else {
      pmc_mode_ = val;
      pmc_addr_ = (pmc_addr_ & 0x0000FFFFU) |
                  (static_cast<std::uint32_t>(val & 0x00FFU) << 16);
      pmc_pending_ = false;
    }
    break;
  case 0xF: // AL
    acc_ = (acc_ & 0xFFFF0000U) | val;
    break;
  default:
    break;
  }
}

std::uint16_t Svp::read_ram_ptr(std::uint8_t mod_bits) noexcept {
  const bool bank1 = (mod_bits & 0x04U) != 0U;
  const std::uint8_t r_idx = mod_bits & 0x07U;
  const std::uint8_t addr = r_[r_idx];
  const std::uint8_t op = (mod_bits >> 3) & 0x03U;
  if (op == 1U)
    ++r_[r_idx];
  else if (op == 2U)
    --r_[r_idx];
  return bank1 ? ram1_[addr] : ram0_[addr];
}

void Svp::write_ram_ptr(std::uint8_t mod_bits, std::uint16_t val) noexcept {
  const bool bank1 = (mod_bits & 0x04U) != 0U;
  const std::uint8_t r_idx = mod_bits & 0x07U;
  const std::uint8_t addr = r_[r_idx];
  const std::uint8_t op = (mod_bits >> 3) & 0x03U;
  if (op == 1U)
    ++r_[r_idx];
  else if (op == 2U)
    --r_[r_idx];
  if (bank1)
    ram1_[addr] = val;
  else
    ram0_[addr] = val;
}

void Svp::step_one() {
  const std::uint16_t op = fetch_code(pc_++);
  const std::uint8_t hi = static_cast<std::uint8_t>(op >> 9);

  if (op == 0x0000U) { // NOP
    return;
  }

  switch (hi) {
  case 0x00: { // ld d, s
    const std::uint8_t d = static_cast<std::uint8_t>((op >> 4) & 0x0FU);
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    if (d == 6 && s == 5) { // ret
      pc_ = read_reg(5);
    } else {
      write_reg(d, read_reg(s));
    }
    break;
  }
  case 0x02: { // ld d, (ri)
    const std::uint8_t d = static_cast<std::uint8_t>((op >> 4) & 0x0FU);
    const std::uint8_t ri = static_cast<std::uint8_t>((op & 0x0FU) |
                                                      ((op >> 4) & 0x10U));
    write_reg(d, read_ram_ptr(ri));
    break;
  }
  case 0x03: { // ld (ri), s
    const std::uint8_t s = static_cast<std::uint8_t>((op >> 4) & 0x0FU);
    const std::uint8_t ri = static_cast<std::uint8_t>(op & 0x0FU);
    write_ram_ptr(ri, read_reg(s));
    break;
  }
  case 0x09: { // ld d, imm16
    const std::uint8_t d = static_cast<std::uint8_t>((op >> 4) & 0x0FU);
    const std::uint16_t imm = fetch_code(pc_++);
    write_reg(d, imm);
    break;
  }
  case 0x10: { // sub a, s
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    const std::uint32_t v = static_cast<std::uint32_t>(read_reg(s)) << 16;
    acc_ -= v;
    update_flags(acc_);
    break;
  }
  case 0x18: { // cmp a, s
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    const std::uint32_t v = static_cast<std::uint32_t>(read_reg(s)) << 16;
    update_flags(acc_ - v);
    break;
  }
  case 0x20: { // add a, s
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    const std::uint32_t v = static_cast<std::uint32_t>(read_reg(s)) << 16;
    acc_ += v;
    update_flags(acc_);
    break;
  }
  case 0x24: { // call cond, addr
    const std::uint16_t target = fetch_code(pc_++);
    if (cond_true(static_cast<std::uint8_t>((op >> 4) & 0x0FU),
                  (op & 0x0100U) != 0U)) {
      write_reg(5, pc_);
      pc_ = target;
    }
    break;
  }
  case 0x26: { // bra cond, addr
    const std::uint16_t target = fetch_code(pc_++);
    if (cond_true(static_cast<std::uint8_t>((op >> 4) & 0x0FU),
                  (op & 0x0100U) != 0U)) {
      pc_ = target;
    }
    break;
  }
  case 0x28: { // and a, s
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    acc_ &= (static_cast<std::uint32_t>(read_reg(s)) << 16) | 0xFFFFU;
    update_flags(acc_);
    break;
  }
  case 0x30: { // or a, s
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    acc_ |= static_cast<std::uint32_t>(read_reg(s)) << 16;
    update_flags(acc_);
    break;
  }
  case 0x38: { // eor a, s
    const std::uint8_t s = static_cast<std::uint8_t>(op & 0x0FU);
    acc_ ^= static_cast<std::uint32_t>(read_reg(s)) << 16;
    update_flags(acc_);
    break;
  }
  case 0x48: { // mpys (X * Y -> P, A -= P)
    acc_ -= prod_;
    update_flags(acc_);
    break;
  }
  case 0x4A: { // mpya (X * Y -> P, A += P)
    acc_ += prod_;
    update_flags(acc_);
    break;
  }
  case 0x4C: { // mld (A = 0, P = X * Y)
    acc_ = 0;
    update_flags(acc_);
    break;
  }
  case 0x7E: { // halt / custom idle
    status_ |= 0x0001U;
    break;
  }
  default:
    break;
  }
}

void Svp::run_cycles(int cycles) {
  if (!present_ || halted() || cycles <= 0) {
    return;
  }
  int left = cycles;
  while (left > 0 && !halted()) {
    step_one();
    --left;
  }
}

std::uint16_t Svp::read16(std::uint32_t address) const noexcept {
  const std::uint32_t a = address & 0xFFFFFEU;
  if (a >= 0x300000U && a <= 0x31FFFFU) {
    return dram_[(a - 0x300000U) >> 1];
  }
  if (a >= 0x390000U && a <= 0x39FFFFU) {
    // Cell/polygon tile translation view for VDP DMA: maps linear DRAM
    // byte-packed polygon pixels into 8x8 4bpp Mega Drive tile order.
    const std::uint32_t word_off = (a - 0x390000U) >> 1;
    const std::uint32_t tile_idx = word_off >> 4;
    const std::uint32_t row_in_tile = (word_off >> 1) & 0x07U;
    const std::uint32_t half = word_off & 1U;
    const std::uint32_t dram_idx =
        ((tile_idx * 16U) + row_in_tile * 2U + half) & (kDramWords - 1U);
    return dram_[dram_idx];
  }
  if (a == 0xA15000U || a == 0xA15002U) {
    return xst_;
  }
  if (a == 0xA15004U) {
    return status_;
  }
  return 0xFFFFU;
}

void Svp::write16(std::uint32_t address, std::uint16_t value) noexcept {
  const std::uint32_t a = address & 0xFFFFFEU;
  if (a >= 0x300000U && a <= 0x31FFFFU) {
    dram_[(a - 0x300000U) >> 1] = value;
    return;
  }
  if (a == 0xA15000U || a == 0xA15002U) {
    xst_ = value;
    status_ &= static_cast<std::uint16_t>(~0x0002U);
    return;
  }
  if (a == 0xA15004U) {
    status_ = static_cast<std::uint16_t>((status_ & ~0x0001U) | (value & 0x0001U));
  }
}

void Svp::save(StateWriter &w) const {
  w.boolean(present_);
  if (!present_) {
    return;
  }
  for (const auto v : iram_)
    w.u16(v);
  for (const auto v : dram_)
    w.u16(v);
  for (const auto v : ram0_)
    w.u16(v);
  for (const auto v : ram1_)
    w.u16(v);
  w.u16(pc_);
  w.u16(x_);
  w.u16(y_);
  w.u32(acc_);
  w.u32(prod_);
  w.u16(st_);
  for (const auto v : stack_)
    w.u16(v);
  w.u8(sp_);
  for (const auto v : r_)
    w.u8(v);
  w.u16(xst_);
  w.u16(status_);
  w.u32(pmc_addr_);
  w.u16(pmc_mode_);
  w.boolean(pmc_pending_);
}

void Svp::load(StateReader &r) {
  present_ = r.boolean();
  if (!present_) {
    return;
  }
  for (auto &v : iram_)
    v = r.u16();
  for (auto &v : dram_)
    v = r.u16();
  for (auto &v : ram0_)
    v = r.u16();
  for (auto &v : ram1_)
    v = r.u16();
  pc_ = r.u16();
  x_ = r.u16();
  y_ = r.u16();
  acc_ = r.u32();
  prod_ = r.u32();
  st_ = r.u16();
  for (auto &v : stack_)
    v = r.u16();
  sp_ = r.u8();
  for (auto &v : r_)
    v = r.u8();
  xst_ = r.u16();
  status_ = r.u16();
  pmc_addr_ = r.u32();
  pmc_mode_ = r.u16();
  pmc_pending_ = r.boolean();
}

} // namespace tessera::md
