#include "md/bus.hpp"

namespace tessera::md {
namespace {
constexpr std::uint32_t kMask = 0xFFFFFF;

std::uint32_t device_offset(Target t, std::uint32_t a) noexcept {
  switch (t) {
  case Target::z80_area:
    return a - 0xA00000;
  case Target::io:
  case Target::z80_control:
    return a - 0xA10000;
  case Target::mapper:
    return a - 0xA130F0;
  case Target::tmss:
    return a - 0xA14000;
  case Target::vdp:
    return a & 0x1F;
  default:
    return a;
  }
}
} // namespace

Target classify(std::uint32_t address) noexcept {
  const std::uint32_t a = address & kMask;
  if (a < 0x400000)
    return Target::rom;
  if (a >= 0xE00000)
    return Target::work_ram;
  if (a >= 0xC00000 && a < 0xE00000)
    return Target::vdp;
  if (a >= 0xA00000 && a < 0xA10000)
    return Target::z80_area;
  if (a >= 0xA10000 && a < 0xA11000)
    return Target::io;
  if (a >= 0xA11000 && a < 0xA12000)
    return Target::z80_control;
  if (a >= 0xA130F0 && a <= 0xA130FF)
    return Target::mapper;
  if (a >= 0xA14000 && a < 0xA14004)
    return Target::tmss;
  return Target::unmapped;
}

Bus::Bus(std::vector<std::uint8_t> rom, BusDevices &devices, Mapper mapper,
         Sram *sram)
    : rom_(std::move(rom)), devices_(devices), mapper_(mapper), sram_(sram) {}

// Offset inside the ROM image of a cartridge address. With SSF2, slot 0
// (first 512 KiB) is fixed and slots 1-7 follow the bank registers; a bank
// past the end of the image wraps over it.
std::uint32_t Bus::rom_offset(std::uint32_t a) const noexcept {
  if (mapper_ != Mapper::ssf2 || a < 0x80000 || rom_.empty())
    return a;
  const std::uint64_t offset =
      std::uint64_t{banks_[a >> 19]} * 0x80000U + (a & 0x7FFFFU);
  return static_cast<std::uint32_t>(offset % rom_.size());
}

void Bus::write_mapper(std::uint32_t a, std::uint8_t value) noexcept {
  const std::uint32_t reg = a & 0xF; // registers live on odd bytes
  if (reg == 1) { // $A130F1: bit 0 maps the SRAM, bit 1 write-protects it
    sram_mapped_ = (value & 1U) != 0;
    sram_protected_ = (value & 2U) != 0;
  } else if (mapper_ == Mapper::ssf2 && (reg & 1U) != 0 && reg >= 3) {
    banks_[(reg - 1) / 2] = value & 0x3F;
  }
}

std::uint8_t Bus::read8(std::uint32_t address) {
  const std::uint32_t a = address & kMask;
  if (mcd_ && (a < 0x800000U || (a >= 0xA12000U && a <= 0xA1202FU))) {
    return mcd_->mcd_read8(a);
  }
  if (svp_ && svp_->present() &&
      ((a >= 0x300000U && a <= 0x31FFFFU) ||
       (a >= 0x390000U && a <= 0x39FFFFU) ||
       (a >= 0xA15000U && a <= 0xA1500FU))) {
    const std::uint16_t w = svp_->read16(a);
    return static_cast<std::uint8_t>((a & 1U) ? w : (w >> 8));
  }
  if (unlicensed_ && unlicensed_->present() && unlicensed_->handles_read(a)) {
    return unlicensed_->read8(a);
  }
  if (pico_ && pico_->present() && Pico::handles_addr(a)) {
    return pico_->read8(a);
  }
  switch (const Target t = classify(a)) {
  case Target::rom: {
    if (jcart_ && jcart_->present() && JCart::is_jcart_addr(a)) {
      const std::uint16_t w = jcart_->read16();
      return static_cast<std::uint8_t>((a & 1U) ? w : (w >> 8));
    }
    if (eeprom_ && eeprom_->contains_addr(a))
      return eeprom_->read8(a);
    if (sram_hit(a))
      return sram_->read8(a);
    for (const auto &patch : rom_patches_)
      if ((a & ~1U) == patch.address)
        return static_cast<std::uint8_t>((a & 1U) ? patch.data
                                                  : patch.data >> 8);
    if (flash_ && flash_->present())
      return flash_->read8(rom_offset(a));
    if ((mapper_ == Mapper::lock_on_s2 || mapper_ == Mapper::lock_on_s3) &&
        a >= 0x200000U) {
      if (mapper_ == Mapper::lock_on_s2 && a >= 0x300000U && sram_mapped_) {
        const std::uint32_t patch_off = 0x200000U + (a - 0x300000U);
        return patch_off < rom_.size() ? rom_[patch_off] : kUnmappedByte;
      }
      if (!locked_rom_.empty()) {
        const std::uint32_t lo = (a - 0x200000U) % locked_rom_.size();
        return locked_rom_[lo];
      }
    }
    const std::uint32_t o = rom_offset(a);
    return o < rom_.size() ? rom_[o] : kUnmappedByte;
  }
  case Target::work_ram:
    return ram_[a & 0xFFFF];
  case Target::unmapped:
  case Target::mapper:
    return kUnmappedByte;
  default:
    return static_cast<std::uint8_t>(
        devices_.read(t, device_offset(t, a), false));
  }
}

std::uint16_t Bus::read16(std::uint32_t address) {
  const std::uint32_t a = address & kMask & ~1U;
  if (mcd_ && (a < 0x800000U || (a >= 0xA12000U && a <= 0xA1202FU))) {
    return mcd_->mcd_read16(a);
  }
  if (svp_ && svp_->present() &&
      ((a >= 0x300000U && a <= 0x31FFFFU) ||
       (a >= 0x390000U && a <= 0x39FFFFU) ||
       (a >= 0xA15000U && a <= 0xA1500FU))) {
    return svp_->read16(a);
  }
  if (unlicensed_ && unlicensed_->present() &&
      (unlicensed_->handles_read(a) || unlicensed_->handles_read(a + 1U))) {
    return static_cast<std::uint16_t>((unlicensed_->read8(a) << 8) |
                                      unlicensed_->read8(a + 1U));
  }
  if (pico_ && pico_->present() && Pico::handles_addr(a)) {
    return static_cast<std::uint16_t>((pico_->read8(a) << 8) |
                                      pico_->read8(a + 1U));
  }
  switch (const Target t = classify(a)) {
  case Target::rom: {
    if (jcart_ && jcart_->present() && JCart::is_jcart_addr(a))
      return jcart_->read16();
    if (eeprom_ &&
        (eeprom_->contains_addr(a) || eeprom_->contains_addr(a + 1U)))
      return static_cast<std::uint16_t>((eeprom_->read8(a) << 8) |
                                        eeprom_->read8(a + 1U));
    if (sram_hit(a))
      return static_cast<std::uint16_t>((sram_->read8(a) << 8) |
                                        sram_->read8(a + 1));
    for (const auto &patch : rom_patches_)
      if (a == patch.address)
        return patch.data;
    if (flash_ && flash_->present()) {
      const std::uint32_t o = rom_offset(a);
      return static_cast<std::uint16_t>((flash_->read8(o) << 8) |
                                        flash_->read8(o + 1U));
    }
    if ((mapper_ == Mapper::lock_on_s2 || mapper_ == Mapper::lock_on_s3) &&
        a >= 0x200000U) {
      if (mapper_ == Mapper::lock_on_s2 && a >= 0x300000U && sram_mapped_) {
        const std::uint32_t patch_off = 0x200000U + (a - 0x300000U);
        return patch_off + 1U < rom_.size()
                   ? static_cast<std::uint16_t>((rom_[patch_off] << 8) |
                                                rom_[patch_off + 1U])
                   : kUnmappedWord;
      }
      if (!locked_rom_.empty() && a - 0x200000U + 1U < locked_rom_.size()) {
        const std::uint32_t lo = a - 0x200000U;
        return static_cast<std::uint16_t>((locked_rom_[lo] << 8) |
                                          locked_rom_[lo + 1U]);
      }
    }
    const std::uint32_t o = rom_offset(a);
    return o + 1 < rom_.size()
               ? static_cast<std::uint16_t>((rom_[o] << 8) | rom_[o + 1])
               : kUnmappedWord;
  }
  case Target::work_ram:
    return static_cast<std::uint16_t>((ram_[a & 0xFFFF] << 8) |
                                      ram_[(a + 1) & 0xFFFF]);
  case Target::unmapped:
  case Target::mapper:
    return kUnmappedWord;
  default:
    return devices_.read(t, device_offset(t, a), true);
  }
}

std::uint32_t Bus::read32(std::uint32_t address) {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}

void Bus::write8(std::uint32_t address, std::uint8_t value) {
  const std::uint32_t a = address & kMask;
  if (mcd_ && (a < 0x800000U || (a >= 0xA12000U && a <= 0xA1202FU))) {
    mcd_->mcd_write8(a, value);
    return;
  }
  if (svp_ && svp_->present() &&
      ((a >= 0x300000U && a <= 0x31FFFFU) ||
       (a >= 0xA15000U && a <= 0xA1500FU))) {
    svp_->write16(a, (a & 1U) ? value
                              : static_cast<std::uint16_t>(value << 8));
    return;
  }
  if (unlicensed_ && unlicensed_->present() && unlicensed_->handles_write(a)) {
    unlicensed_->write8(a, value);
    return;
  }
  if (pico_ && pico_->present() && Pico::handles_addr(a)) {
    pico_->write8(a, value);
    return;
  }
  switch (const Target t = classify(a)) {
  case Target::rom:
    if (jcart_ && jcart_->present() && JCart::is_jcart_addr(a)) {
      jcart_->write16(value);
      return;
    }
    if (eeprom_ && eeprom_->contains_addr(a)) {
      eeprom_->write8(a, value);
      return;
    }
    if (flash_ && flash_->present()) {
      flash_->write8(rom_offset(a), value);
      return;
    }
    if (sram_hit(a) && !sram_protected_)
      sram_->write8(a, value);
    return;
  case Target::unmapped:
    return;
  case Target::mapper:
    write_mapper(a, value);
    return;
  case Target::work_ram:
    ram_[a & 0xFFFF] = value;
    return;
  default:
    devices_.write(t, device_offset(t, a), value, false);
    return;
  }
}

void Bus::write16(std::uint32_t address, std::uint16_t value) {
  const std::uint32_t a = address & kMask & ~1U;
  if (mcd_ && (a < 0x800000U || (a >= 0xA12000U && a <= 0xA1202FU))) {
    mcd_->mcd_write16(a, value);
    return;
  }
  if (svp_ && svp_->present() &&
      ((a >= 0x300000U && a <= 0x31FFFFU) ||
       (a >= 0xA15000U && a <= 0xA1500FU))) {
    svp_->write16(a, value);
    return;
  }
  if (unlicensed_ && unlicensed_->present() &&
      (unlicensed_->handles_write(a) || unlicensed_->handles_write(a + 1U))) {
    unlicensed_->write8(a, static_cast<std::uint8_t>(value >> 8));
    unlicensed_->write8(a + 1U, static_cast<std::uint8_t>(value));
    return;
  }
  if (pico_ && pico_->present() && Pico::handles_addr(a)) {
    pico_->write8(a, static_cast<std::uint8_t>(value >> 8));
    pico_->write8(a + 1U, static_cast<std::uint8_t>(value));
    return;
  }
  switch (const Target t = classify(a)) {
  case Target::rom:
    if (jcart_ && jcart_->present() && JCart::is_jcart_addr(a)) {
      jcart_->write16(value);
      return;
    }
    if (eeprom_ &&
        (eeprom_->contains_addr(a) || eeprom_->contains_addr(a + 1U))) {
      if (eeprom_->contains_addr(a))
        eeprom_->write8(a, static_cast<std::uint8_t>(value >> 8));
      if (eeprom_->contains_addr(a + 1U))
        eeprom_->write8(a + 1U, static_cast<std::uint8_t>(value));
      return;
    }
    if (flash_ && flash_->present()) {
      const std::uint32_t o = rom_offset(a);
      flash_->write8(o, static_cast<std::uint8_t>(value >> 8));
      flash_->write8(o + 1U, static_cast<std::uint8_t>(value));
      return;
    }
    if (sram_hit(a) && !sram_protected_) {
      sram_->write8(a, static_cast<std::uint8_t>(value >> 8));
      sram_->write8(a + 1, static_cast<std::uint8_t>(value));
    }
    return;
  case Target::unmapped:
    return;
  case Target::mapper:
    write_mapper(a | 1U, static_cast<std::uint8_t>(value)); // low byte, odd reg
    return;
  case Target::work_ram:
    ram_[a & 0xFFFF] = static_cast<std::uint8_t>(value >> 8);
    ram_[(a + 1) & 0xFFFF] = static_cast<std::uint8_t>(value);
    return;
  default:
    devices_.write(t, device_offset(t, a), value, true);
    return;
  }
}

void Bus::write32(std::uint32_t address, std::uint32_t value) {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value));
}

void Bus::save(StateWriter &w) const {
  w.bytes(ram_);
  w.array(banks_);
  w.boolean(sram_mapped_);
  w.boolean(sram_protected_);
}

void Bus::load(StateReader &r) {
  r.bytes(ram_);
  r.array(banks_);
  sram_mapped_ = r.boolean();
  sram_protected_ = r.boolean();
}

} // namespace tessera::md
