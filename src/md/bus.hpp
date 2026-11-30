// 68000 bus of the native Mega Drive core (spec 008, TP-101.4).
// Routes the 24 bit address space to the cartridge ROM, the work RAM and the
// devices (Z80 area, I/O, Z80 control, VDP). Multi-byte accesses are big
// endian; a long access is two word accesses, high word first.
#pragma once
#include "md/machine.hpp"
#include "md/special_cart.hpp"
#include "md/pico.hpp"
#include "md/sram.hpp"
#include "md/state_io.hpp"
#include "md/svp.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::md {

// Value read from an address nothing answers at. Provisional until the plane
// «memoria» of the differential bench compares it with gpgx (TP-005, G1).
inline constexpr std::uint8_t kUnmappedByte = 0xFF;
inline constexpr std::uint16_t kUnmappedWord = 0xFFFF;

enum class Target : std::uint8_t {
  rom,         ///< 000000-3FFFFF
  z80_area,    ///< A00000-A0FFFF (offset from A00000)
  io,          ///< A10000-A10FFF (offset from A10000)
  z80_control, ///< A11000-A11FFF (offset from A10000: bus request, reset)
  mapper,      ///< A130F0-A130FF (offset from A130F0)
  tmss,        ///< A14000-A14003 (offset from A14000)
  vdp,         ///< C00000-DFFFFF (offset = address & 0x1F)
  work_ram,    ///< E00000-FFFFFF, 64 KiB mirrored
  unmapped
};

Target classify(std::uint32_t address) noexcept;

// What lives behind the bus. `word` tells a 16 bit access from an 8 bit one;
// for bytes the value is in the low 8 bits.
class BusDevices {
public:
  virtual ~BusDevices() = default;
  virtual std::uint16_t read(Target target, std::uint32_t offset,
                             bool word) = 0;
  virtual void write(Target target, std::uint32_t offset, std::uint16_t value,
                     bool word) = 0;
};

class IMcdBusExpansion {
public:
  virtual ~IMcdBusExpansion() = default;
  virtual std::uint8_t mcd_read8(std::uint32_t addr) = 0;
  virtual std::uint16_t mcd_read16(std::uint32_t addr) = 0;
  virtual void mcd_write8(std::uint32_t addr, std::uint8_t val) = 0;
  virtual void mcd_write16(std::uint32_t addr, std::uint16_t val) = 0;
};

class Bus {
public:
  Bus(std::vector<std::uint8_t> rom, BusDevices &devices,
      Mapper mapper = Mapper::none, Sram *sram = nullptr);

  std::uint8_t read8(std::uint32_t address);
  std::uint16_t read16(std::uint32_t address);
  std::uint32_t read32(std::uint32_t address);
  void write8(std::uint32_t address, std::uint8_t value);
  void write16(std::uint32_t address, std::uint16_t value);
  void write32(std::uint32_t address, std::uint32_t value);

  /// Cartridge patches (cheats, TP-111): what a ROM read at the even `address`
  /// answers instead of the cartridge. Not in the savestate. An empty list
  /// restores the cartridge.
  struct RomPatch {
    std::uint32_t address;
    std::uint16_t data;
  };
  void set_rom_patches(std::vector<RomPatch> patches) {
    rom_patches_ = std::move(patches);
  }

  void attach_eeprom(Eeprom *eeprom) noexcept { eeprom_ = eeprom; }
  void attach_jcart(JCart *jcart) noexcept { jcart_ = jcart; }
  void attach_flash(FlashCart *flash) noexcept { flash_ = flash; }
  void attach_svp(Svp *svp) noexcept { svp_ = svp; }
  void attach_pico(Pico *pico) noexcept { pico_ = pico; }
  void attach_unlicensed(UnlicensedMapper *unlicensed) noexcept {
    unlicensed_ = unlicensed;
  }
  void attach_mcd(IMcdBusExpansion *mcd) noexcept { mcd_ = mcd; }
  void set_locked_rom(std::vector<std::uint8_t> locked_rom) {
    locked_rom_ = std::move(locked_rom);
  }

  std::span<const std::uint8_t> rom() const noexcept { return rom_; }
  std::span<const std::uint8_t> work_ram() const noexcept { return ram_; }
  std::span<std::uint8_t> work_ram() noexcept { return ram_; }

  /// Savestate: work RAM and mapper registers (the ROM is the content).
  void save(StateWriter &w) const;
  void load(StateReader &r);

private:
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> locked_rom_;
  std::vector<RomPatch> rom_patches_;
  std::array<std::uint8_t, 0x10000> ram_{};
  std::uint32_t rom_offset(std::uint32_t address) const noexcept;
  void write_mapper(std::uint32_t address, std::uint8_t value) noexcept;

  BusDevices &devices_;
  Mapper mapper_;
  /// SSF2: 512 KiB bank mapped in each of the 8 slots of the 4 MiB window.
  std::array<std::uint8_t, 8> banks_{0, 1, 2, 3, 4, 5, 6, 7};
  Sram *sram_;
  Eeprom *eeprom_ = nullptr;
  JCart *jcart_ = nullptr;
  FlashCart *flash_ = nullptr;
  Svp *svp_ = nullptr;
  Pico *pico_ = nullptr;
  UnlicensedMapper *unlicensed_ = nullptr;
  IMcdBusExpansion *mcd_ = nullptr;
  bool sram_mapped_ = false;
  bool sram_protected_ = false;

  bool sram_hit(std::uint32_t address) const noexcept {
    return sram_mapped_ && sram_ != nullptr && sram_->contains(address);
  }
};

} // namespace tessera::md
