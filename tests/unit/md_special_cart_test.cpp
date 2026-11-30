#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "md/bus.hpp"
#include "md/input.hpp"
#include "md/md_backend.hpp"
#include "md/special_cart.hpp"
#include "md/system.hpp"

#include <array>
#include <cstdint>
#include <vector>

using namespace tessera::md;

namespace {

class DummyDevices : public BusDevices {
public:
  std::uint16_t read(Target, std::uint32_t, bool) override { return 0xFFFF; }
  void write(Target, std::uint32_t, std::uint16_t, bool) override {}
};

void i2c_write_bit(Bus &bus, bool sda) {
  const std::uint8_t sda_b = sda ? 0x01U : 0x00U;
  bus.write8(0x200001, sda_b);                               // SCL=0, SDA=sda
  bus.write8(0x200001, static_cast<uint8_t>(0x02U | sda_b)); // SCL=1
  bus.write8(0x200001, sda_b);                               // SCL=0
}

bool i2c_read_bit(Bus &bus) {
  bus.write8(0x200001, 0x01U); // release SDA, SCL=0
  bus.write8(0x200001, 0x03U); // SCL=1
  const bool bit = (bus.read8(0x200001) & 0x01U) != 0;
  bus.write8(0x200001, 0x01U); // SCL=0
  return bit;
}

void i2c_start(Bus &bus) {
  bus.write8(0x200001, 0x03U); // SCL=1, SDA=1
  bus.write8(0x200001, 0x02U); // SCL=1, SDA=0 (START)
  bus.write8(0x200001, 0x00U); // SCL=0
}

void i2c_stop(Bus &bus) {
  bus.write8(0x200001, 0x00U); // SCL=0, SDA=0
  bus.write8(0x200001, 0x02U); // SCL=1, SDA=0
  bus.write8(0x200001, 0x03U); // SCL=1, SDA=1 (STOP)
}

bool i2c_send_byte(Bus &bus, std::uint8_t b) {
  for (int i = 7; i >= 0; --i)
    i2c_write_bit(bus, ((b >> i) & 1U) != 0);
  return !i2c_read_bit(bus); // ACK is low
}

std::uint8_t i2c_recv_byte(Bus &bus, bool ack) {
  std::uint8_t v = 0;
  for (int i = 7; i >= 0; --i)
    if (i2c_read_bit(bus))
      v |= static_cast<std::uint8_t>(1U << i);
  i2c_write_bit(bus, !ack); // 0 = ACK, 1 = NACK
  return v;
}

void spi_xfer_byte(Eeprom &e, std::uint8_t out, std::uint8_t &in) {
  in = 0;
  for (int i = 7; i >= 0; --i) {
    const bool mosi = ((out >> i) & 1U) != 0;
    e.drive_spi(true, false, mosi);
    e.drive_spi(true, true, mosi);
    if (e.data_out())
      in |= static_cast<std::uint8_t>(1U << i);
  }
}

void mw_send_bits(Eeprom &e, std::uint32_t val, int count) {
  for (int i = count - 1; i >= 0; --i) {
    const bool di = ((val >> i) & 1U) != 0;
    e.drive_microwire(true, false, di);
    e.drive_microwire(true, true, di);
  }
}

std::uint16_t mw_recv_bits(Eeprom &e, int count) {
  std::uint16_t v = 0;
  for (int i = count - 1; i >= 0; --i) {
    if (e.data_out())
      v |= static_cast<std::uint16_t>(1U << i);
    e.drive_microwire(true, false, false);
    e.drive_microwire(true, true, false);
  }
  return v;
}

} // namespace

TEST_CASE("EEPROM I2C 24C02 write, sequential read, srm and savestate") {
  EepromSpec spec;
  spec.protocol = EepromProtocol::i2c;
  spec.size_bytes = 256;
  spec.page_size = 8;
  spec.addr_bytes = 1;
  Eeprom eeprom(spec);
  DummyDevices dev;
  Bus bus(std::vector<std::uint8_t>(0x100000, 0x00), dev);
  bus.attach_eeprom(&eeprom);

  i2c_start(bus);
  CHECK(i2c_send_byte(bus, 0xA0)); // write
  CHECK(i2c_send_byte(bus, 0x10)); // addr 0x10
  CHECK(i2c_send_byte(bus, 0x42));
  CHECK(i2c_send_byte(bus, 0x99));
  i2c_stop(bus);

  CHECK(eeprom.dirty());
  CHECK(eeprom.to_srm()[0x10] == 0x42);
  CHECK(eeprom.to_srm()[0x11] == 0x99);

  // Random sequential read from 0x10
  i2c_start(bus);
  CHECK(i2c_send_byte(bus, 0xA0));
  CHECK(i2c_send_byte(bus, 0x10));
  i2c_start(bus);
  CHECK(i2c_send_byte(bus, 0xA1));
  CHECK(i2c_recv_byte(bus, true) == 0x42);
  CHECK(i2c_recv_byte(bus, false) == 0x99);
  i2c_stop(bus);

  // Savestate round-trip
  std::vector<std::uint8_t> state_buf;
  StateWriter w(state_buf);
  eeprom.save(w);
  Eeprom restored(spec);
  StateReader r(state_buf);
  restored.load(r);
  CHECK(restored.to_srm() == eeprom.to_srm());
  CHECK(restored.dirty());

  // Byte-compatible .srm reload clears dirty flag
  const auto srm = eeprom.to_srm();
  Eeprom from_srm(spec);
  CHECK(from_srm.load_srm(srm));
  CHECK(!from_srm.dirty());
  CHECK(from_srm.to_srm()[0x10] == 0x42);
}

TEST_CASE("EEPROM SPI 25xx WREN, WRITE, READ") {
  EepromSpec spec;
  spec.protocol = EepromProtocol::spi;
  spec.size_bytes = 512;
  spec.addr_bytes = 2;
  Eeprom eeprom(spec);

  std::uint8_t dummy = 0;
  // WREN
  eeprom.drive_spi(false, false, false);
  spi_xfer_byte(eeprom, 0x06, dummy);
  eeprom.drive_spi(false, false, false);

  // WRITE 0xAB at 0x0123
  spi_xfer_byte(eeprom, 0x02, dummy);
  spi_xfer_byte(eeprom, 0x01, dummy);
  spi_xfer_byte(eeprom, 0x23, dummy);
  spi_xfer_byte(eeprom, 0xAB, dummy);
  eeprom.drive_spi(false, false, false);

  CHECK(eeprom.to_srm()[0x0123] == 0xAB);

  // READ from 0x0123
  std::uint8_t got = 0;
  spi_xfer_byte(eeprom, 0x03, dummy);
  spi_xfer_byte(eeprom, 0x01, dummy);
  spi_xfer_byte(eeprom, 0x23, dummy);
  spi_xfer_byte(eeprom, 0x00, got);
  eeprom.drive_spi(false, false, false);
  CHECK(got == 0xAB);
}

TEST_CASE("EEPROM Microwire 93C46 EWEN, WRITE, READ 16-bit") {
  EepromSpec spec;
  spec.protocol = EepromProtocol::microwire;
  spec.size_bytes = 128;
  spec.mw_addr_bits = 6;
  spec.mw_16bit = true;
  Eeprom eeprom(spec);

  // EWEN: start=1, op=00, addr=11xxxx (0b1_00_110000 = 0x130)
  eeprom.drive_microwire(false, false, false);
  mw_send_bits(eeprom, 0x130U, 9);
  eeprom.drive_microwire(false, false, false);

  // WRITE: start=1, op=01, addr=0x05, data=0xCAFE
  mw_send_bits(eeprom, (1U << 8) | (1U << 6) | 0x05U, 9);
  mw_send_bits(eeprom, 0xCAFEU, 16);
  eeprom.drive_microwire(false, false, false);

  CHECK(eeprom.to_srm()[0x05 * 2] == 0xCA);
  CHECK(eeprom.to_srm()[0x05 * 2 + 1] == 0xFE);

  // READ: start=1, op=10, addr=0x05
  mw_send_bits(eeprom, (1U << 8) | (2U << 6) | 0x05U, 9);
  const std::uint16_t got = mw_recv_bits(eeprom, 16);
  eeprom.drive_microwire(false, false, false);
  CHECK(got == 0xCAFEU);
}

TEST_CASE("J-Cart ports 3 and 4 via Bus") {
  JCart jcart;
  jcart.set_present(true);
  jcart.set_pad(0, kPadUp | kPadC);
  jcart.set_pad(1, kPadA | kPadStart);

  DummyDevices dev;
  Bus bus(std::vector<std::uint8_t>(0x400000, 0x00), dev);
  bus.attach_jcart(&jcart);

  // TH=1: reads Up/Down/Left/Right/B/C (active low)
  bus.write16(0x38FFFE, 0x0001);
  const std::uint16_t th1 = bus.read16(0x38FFFE);
  CHECK((th1 & 0x003FU) == (0x3FU & ~(0x01U | 0x20U))); // port 3: Up+C
  CHECK(((th1 >> 8) & 0x003FU) == 0x3FU); // port 4: none pressed in TH=1

  // TH=0: reads Up/Down/A/Start
  bus.write16(0x38FFFE, 0x0000);
  const std::uint16_t th0 = bus.read16(0x38FFFE);
  CHECK(((th0 >> 8) & 0x003FU) ==
        (0x33U & ~(0x10U | 0x20U))); // port 4: A+Start
}

TEST_CASE("FlashCart AMD/SST program, autoselect and sector erase via Bus") {
  FlashCart flash;
  std::vector<std::uint8_t> img(8192, 0xFF);
  img[0] = 0x12;
  flash.init({true, 0xBF, 0xB7, 4096}, img);

  DummyDevices dev;
  Bus bus(std::vector<std::uint8_t>(8192, 0x00), dev);
  bus.attach_flash(&flash);

  CHECK(bus.read8(0) == 0x12);

  // Autoselect ID
  bus.write8(0x5555, 0xAA);
  bus.write8(0x2AAA, 0x55);
  bus.write8(0x5555, 0x90);
  CHECK(bus.read8(0) == 0xBF);
  CHECK(bus.read8(1) == 0xB7);
  bus.write8(0, 0xF0);
  CHECK(bus.read8(0) == 0x12);

  // Program byte at 0x1200 (sector 1)
  bus.write8(0x5555, 0xAA);
  bus.write8(0x2AAA, 0x55);
  bus.write8(0x5555, 0xA0);
  bus.write8(0x1200, 0x5A);
  CHECK(bus.read8(0x1200) == 0x5A);
  CHECK(flash.dirty());

  // Sector erase sector 1 (0x1000..0x1FFF), sector 0 untouched
  bus.write8(0x5555, 0xAA);
  bus.write8(0x2AAA, 0x55);
  bus.write8(0x5555, 0x80);
  bus.write8(0x5555, 0xAA);
  bus.write8(0x2AAA, 0x55);
  bus.write8(0x1200, 0x30);
  CHECK(bus.read8(0x1200) == 0xFF);
  CHECK(bus.read8(0) == 0x12);
}

TEST_CASE("Lock-On Sonic & Knuckles + Sonic 2 UPMEM and Sonic 3 mapping") {
  std::vector<std::uint8_t> sk(0x240000, 0x11);
  sk[0x200000] = 0x77; // UPMEM patch byte
  std::vector<std::uint8_t> s2(0x100000, 0x22);

  DummyDevices dev;
  Bus bus(sk, dev, Mapper::lock_on_s2);
  bus.set_locked_rom(s2);

  CHECK(bus.read8(0x000100) == 0x11);
  CHECK(bus.read8(0x200100) == 0x22);
  CHECK(bus.read8(0x300000) == 0x22);
  // Enable UPMEM patch via $A130F1 bit 0
  bus.write8(0xA130F1, 0x01);
  CHECK(bus.read8(0x300000) == 0x77);
}

TEST_CASE(
    "detect_special_cart identifies I2C, SPI and Microwire EEPROMs by serial") {
  auto make_rom_with_serial = [](std::string_view serial) {
    std::vector<std::uint8_t> rom(0x200, 0);
    std::copy(serial.begin(), serial.end(), rom.begin() + 0x180);
    return rom;
  };

  const auto i2c = detect_special_cart(make_rom_with_serial("GM G-4060   -00"));
  CHECK(i2c.eeprom.protocol == EepromProtocol::i2c);
  CHECK(i2c.eeprom.size_bytes == 128);

  const auto spi = detect_special_cart(make_rom_with_serial("GM T-120106 -00"));
  CHECK(spi.eeprom.protocol == EepromProtocol::spi);
  CHECK(spi.eeprom.size_bytes == 512);

  const auto mw = detect_special_cart(make_rom_with_serial("GM T-120146 -00"));
  CHECK(mw.eeprom.protocol == EepromProtocol::microwire);
  CHECK(mw.jcart == true);
}

TEST_CASE(
    "SVP SSP1601 executes instructions, updates DRAM, XST and savestate") {
  std::vector<std::uint8_t> rom(0x2000, 0x00);
  const std::string vr_serial = "GM MK-1229 -00";
  std::copy(vr_serial.begin(), vr_serial.end(), rom.begin() + 0x180);
  const auto detected = detect_special_cart(rom);
  CHECK(detected.svp);

  Svp svp;
  svp.init(rom);
  REQUIRE(svp.present());

  // Build synthetic SSP1601 program at PC = $0400 (ROM byte offset $0800):
  //   ld X, #0x0010      (0x1210 -> hi=0x09, d=1 -> 0x1210, imm 0x0010)
  //   ld Y, #0x0020      (0x1220, imm 0x0020)
  //   mld                (0x9800 -> hi=0x4C)
  //   mpya               (0x9400 -> hi=0x4A) -> A += 0x10 * 0x20 * 2 = 0x0400
  //   (in AL, P>>16 = 0) ld X, #0x0100      (0x1210, imm 0x0100) ld Y, #0x0100
  //   (0x1220, imm 0x0100) -> P = 0x20000 -> P>>16 = 2 mpya (0x9400) -> A_hi =
  //   2 ld PMC, #0x0008    (0x12E0, imm 0x0008) ld PMC, #0x0000    (0x12E0, imm
  //   0x0000) -> PMC addr = 8 ld PM0, A          (0x1283 -> hi=0x00, d=8, s=3
  //   -> 0x0083) -> DRAM[8] = 2 ld XST, #0xCAFE    (0x12D0, imm 0xCAFE) halt
  //   (0xFC00 -> hi=0x7E)
  auto put_rom_word = [&](std::size_t word_addr, std::uint16_t w) {
    rom[word_addr * 2] = static_cast<std::uint8_t>(w >> 8);
    rom[word_addr * 2 + 1] = static_cast<std::uint8_t>(w & 0xFFU);
  };
  std::size_t p = 0x0400;
  put_rom_word(p++, 0x1210);
  put_rom_word(p++, 0x0010);
  put_rom_word(p++, 0x1220);
  put_rom_word(p++, 0x0020);
  put_rom_word(p++, 0x9800);
  put_rom_word(p++, 0x9400);
  put_rom_word(p++, 0x1210);
  put_rom_word(p++, 0x0100);
  put_rom_word(p++, 0x1220);
  put_rom_word(p++, 0x0100);
  put_rom_word(p++, 0x9400);
  put_rom_word(p++, 0x12E0);
  put_rom_word(p++, 0x0008);
  put_rom_word(p++, 0x12E0);
  put_rom_word(p++, 0x0000);
  put_rom_word(p++, 0x0083);
  put_rom_word(p++, 0x12D0);
  put_rom_word(p++, 0xCAFE);
  put_rom_word(p++, 0xFC00);

  svp.run_cycles(64);
  CHECK(svp.halted());
  CHECK(svp.xst() == 0xCAFE);
  CHECK(svp.read16(0xA15000U) == 0xCAFE);
  CHECK(svp.read16(0x300010U) == 2); // DRAM[8] -> 68k addr $300010
  CHECK(svp.read16(0x390010U) == 2); // Polygon tile translation view

  // Savestate round-trip
  std::vector<std::uint8_t> saved;
  StateWriter w(saved);
  svp.save(w);

  Svp restored;
  StateReader r(saved);
  restored.load(r);
  CHECK(r.finished());
  CHECK(restored.xst() == 0xCAFE);
  CHECK(restored.read16(0x300010U) == 2);
  CHECK(restored.halted());
}

TEST_CASE(
    "J-Cart exposes 4 controller ports via NativeBackend and apply_input") {
  std::vector<std::uint8_t> rom(0x2000, 0x00);
  const std::string sega = "SEGA MEGA DRIVE ";
  std::copy(sega.begin(), sega.end(), rom.begin() + 0x100);
  const std::string serial = "GM T-120066 -00";
  std::copy(serial.begin(), serial.end(), rom.begin() + 0x180);
  // Minimal 68k vectors: SP=$00FFFE00, PC=$00000200, BRA.S -2 at $0200
  rom[0] = 0x00;
  rom[1] = 0xFF;
  rom[2] = 0xFE;
  rom[3] = 0x00;
  rom[4] = 0x00;
  rom[5] = 0x00;
  rom[6] = 0x02;
  rom[7] = 0x00;
  rom[0x1A4] = 0x00;
  rom[0x1A5] = 0x00;
  rom[0x1A6] = 0x1F;
  rom[0x1A7] = 0xFF;
  rom[0x200] = 0x60;
  rom[0x201] = 0xFE;

  std::vector<std::uint8_t> mem(65536, 0);
  auto backend = tessera::md::make_backend(
      "megadrive", tessera::wire::View{rom.data(), rom.size()},
      tessera::wire::View{mem.data(), mem.size()});
  CHECK(backend->input_layout() == tessera::kJCartInputLayout);

  tessera::InputState inputs{};
  // Press Start (index 7) on port 2 and Up (index 0) on port 3
  inputs[2 * tessera::kPadControls + 7] = 1;
  inputs[3 * tessera::kPadControls + 0] = 1;
  backend->step(inputs);
  CHECK(backend->latched_inputs()[2 * tessera::kPadControls + 7] == 1);
  CHECK(backend->latched_inputs()[3 * tessera::kPadControls + 0] == 1);
}

TEST_CASE("detect_special_cart identifies Sonic & Knuckles Lock-On and "
          "FlashCart programs") {
  std::vector<std::uint8_t> sk_rom(0x2000, 0x00);
  const std::string sega = "SEGA MEGA DRIVE ";
  std::copy(sega.begin(), sega.end(), sk_rom.begin() + 0x100);
  const std::string sk_serial = "GM MK-1563 -00";
  std::copy(sk_serial.begin(), sk_serial.end(), sk_rom.begin() + 0x180);

  const auto sc = detect_special_cart(sk_rom);
  CHECK(sc.lock_on);

  MachineConfig cfg = MachineConfig::for_region(Region::usa);
  cfg.mapper = Mapper::lock_on_s3;
  System sys(sk_rom, cfg);
  std::vector<std::uint8_t> s3_rom(0x100000, 0x5A);
  sys.attach_lock_on_rom(s3_rom);
  CHECK(sys.bus().read8(0x200000U) == 0x5AU);
}

TEST_CASE("UnlicensedMapper table supports Realtec, Radica, SquirrelKing, "
          "TopFighter and savestate") {
  auto make_unlicensed_rom = [](std::string_view title) {
    std::vector<std::uint8_t> rom(0x80000, 0x00);
    std::copy(title.begin(), title.end(), rom.begin() + 0x120);
    // Mark each 128 KiB / 64 KiB bank with a distinct byte
    for (std::size_t b = 0; b < 8; ++b) {
      rom[b * 0x10000] = static_cast<std::uint8_t>(0x10 + b);
    }
    return rom;
  };

  // Realtec
  {
    const auto rom = make_unlicensed_rom("REALTEC CART");
    const auto sc = detect_special_cart(rom);
    CHECK(sc.unlicensed == UnlicensedKind::realtec);
    UnlicensedMapper m;
    m.init(sc.unlicensed, rom);
    m.write8(0x402000U, 0x02U);
    m.write8(0x404000U, 0x01U); // bank = 3 -> 3 * 0x20000 = 0x60000
    m.write8(0x400000U, 0x01U); // enable
    CHECK(m.handles_read(0x000000U));
    CHECK(m.read8(0x000000U) == 0x16U);
  }

  // Radica multi-cart
  {
    const auto rom = make_unlicensed_rom("RADICA 6-IN-1");
    const auto sc = detect_special_cart(rom);
    CHECK(sc.unlicensed == UnlicensedKind::radica_multicart);
    UnlicensedMapper m;
    m.init(sc.unlicensed, rom);
    m.write8(0xA13004U, 0x00U); // bank = 2
    CHECK(m.handles_read(0x000000U));
    CHECK(m.read8(0x000000U) == 0x12U);
  }

  // SquirrelKing protection latch + savestate
  {
    const auto rom = make_unlicensed_rom("SQUIRREL KING");
    const auto sc = detect_special_cart(rom);
    CHECK(sc.unlicensed == UnlicensedKind::squirrel_king);
    UnlicensedMapper m;
    m.init(sc.unlicensed, rom);
    m.write8(0x400001U, 0x77U);
    CHECK(m.read8(0x400005U) == 0x77U);

    std::vector<std::uint8_t> buf;
    StateWriter w(buf);
    m.save(w);
    UnlicensedMapper m2;
    m2.init(UnlicensedKind::none, rom);
    StateReader r(buf);
    m2.load(r);
    CHECK(r.finished());
    CHECK(m2.read8(0x400005U) == 0x77U);
  }

  // TopFighter
  {
    const auto rom = make_unlicensed_rom("TOP FIGHTER");
    const auto sc = detect_special_cart(rom);
    CHECK(sc.unlicensed == UnlicensedKind::top_fighter);
    UnlicensedMapper m;
    m.init(sc.unlicensed, rom);
    m.write8(0x600000U, 0x01U);
    CHECK(m.handles_read(0x200000U));
    CHECK(m.read8(0x200000U) == 0x14U);
  }
}
