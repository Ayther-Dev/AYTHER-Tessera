#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "mcd/gate_array.hpp"
#include "mcd/sub68k.hpp"

#include <array>
#include <vector>

namespace {

void write_be16(std::span<std::uint8_t> mem, std::size_t off,
                std::uint16_t val) {
  mem[off] = static_cast<std::uint8_t>(val >> 8);
  mem[off + 1] = static_cast<std::uint8_t>(val & 0xFFU);
}

void write_be32(std::span<std::uint8_t> mem, std::size_t off,
                std::uint32_t val) {
  write_be16(mem, off, static_cast<std::uint16_t>(val >> 16));
  write_be16(mem, off + 2, static_cast<std::uint16_t>(val & 0xFFFFU));
}

} // namespace

TEST_CASE("GateArray PRG-RAM bank, write protect and Word-RAM 2M/1M modes") {
  tessera::mcd::GateArray ga;

  // Sub-CPU is halted at power-on (SBRQ=1, SRES=0), so Main can write PRG-RAM.
  ga.main_write16(0xA12002U, 0x0400U); // WP = 4 (first 2 KiB protected)
  ga.main_write16(0x020000U, 0x1234U);
  ga.main_write16(0x021000U, 0x5678U);
  CHECK(ga.main_read16(0x020000U) == 0x1234U);

  // Sub-CPU write to protected region ($000000..$0007FF) is ignored.
  ga.sub_write16(0x000010U, 0xAAAAU);
  CHECK(ga.sub_read16(0x000010U) == 0x0000U);

  // Sub-CPU write above WP ($001000) succeeds.
  ga.sub_write16(0x001000U, 0xBEEFU);
  CHECK(ga.sub_read16(0x001000U) == 0xBEEFU);

  // Word-RAM 2M mode: Main starts owning Word-RAM (RET=1).
  CHECK(ga.word_ram_mode() == tessera::mcd::WordRamMode::Mode2M);
  CHECK_FALSE(ga.word_ram_assigned_to_sub());
  ga.main_write16(0x200000U, 0xCAFEU);
  CHECK(ga.main_read16(0x200000U) == 0xCAFEU);
  CHECK(ga.sub_read16(0x080000U) == 0xFFFFU);

  // Main sets DMNA -> Word-RAM hands over to Sub.
  ga.main_write16(0xA12002U, 0x0402U);
  CHECK(ga.word_ram_assigned_to_sub());
  CHECK(ga.sub_read16(0x080000U) == 0xCAFEU);
  ga.sub_write16(0x080002U, 0xBABEU);

  // Sub sets RET -> Word-RAM returns to Main.
  ga.sub_write16(0xFF8002U, 0x0001U);
  CHECK_FALSE(ga.word_ram_assigned_to_sub());
  CHECK(ga.main_read16(0x200002U) == 0xBABEU);

  // Word-RAM 1M mode: Sub and Main own opposite 128 KiB banks simultaneously.
  ga.sub_write16(0xFF8002U, 0x0004U); // MODE=1 (1M), bank0=Sub, bank1=Main
  CHECK(ga.word_ram_mode() == tessera::mcd::WordRamMode::Mode1M);
  ga.sub_write16(0x0C0000U, 0x1111U);  // Sub writes bank 0
  ga.main_write16(0x200000U, 0x2222U); // Main writes bank 1
  ga.sub_write16(0xFF8002U, 0x0005U);  // Swap banks (RET=1)
  CHECK(ga.main_read16(0x200000U) == 0x1111U);
  CHECK(ga.sub_read16(0x0C0000U) == 0x2222U);
}

TEST_CASE(
    "Sub68k executes synthetic Main<->Sub comm and INT2/INT3 interrupts") {
  tessera::mcd::GateArray ga;
  tessera::mcd::Sub68k sub(ga);

  // Build synthetic Sub-CPU program in PRG-RAM:
  // Vectors: SP = $0007FE00, PC = $00000200, INT2 = $00000300, INT3 = $00000320
  auto prg = ga.prg_ram_mut();
  write_be32(prg, 0x0000, 0x0007FE00U);
  write_be32(prg, 0x0004, 0x00000200U);
  write_be32(prg, 0x0068, 0x00000300U); // Level 2 autovector (INT2)
  write_be32(prg, 0x006C, 0x00000320U); // Level 3 autovector (INT3)

  // At $0200:
  //   MOVE.W #$2000, SR         (46FC 2000) -> enable interrupts (IPL mask 0)
  //   MOVE.W $FF8010, D0        (3039 00FF 8010) -> read Main Comm Cmd 0
  //   ADDQ.W #1, D0             (5240)
  //   MOVE.W D0, $FF8020        (33C0 00FF 8020) -> write Sub Comm Stat 0
  //   BRA.S -2                  (60FE)
  std::size_t p = 0x0200;
  write_be16(prg, p, 0x46FCU);
  p += 2;
  write_be16(prg, p, 0x2000U);
  p += 2;
  write_be16(prg, p, 0x3039U);
  p += 2;
  write_be32(prg, p, 0x00FF8010U);
  p += 4;
  write_be16(prg, p, 0x5240U);
  p += 2;
  write_be16(prg, p, 0x33C0U);
  p += 2;
  write_be32(prg, p, 0x00FF8020U);
  p += 4;
  write_be16(prg, p, 0x60FEU);

  // INT2 handler at $0300:
  //   MOVE.W #$BEEF, $FF8022    (33FC BEEF 00FF 8022)
  //   RTE                       (4E73)
  p = 0x0300;
  write_be16(prg, p, 0x33FCU);
  p += 2;
  write_be16(prg, p, 0xBEEFU);
  p += 2;
  write_be32(prg, p, 0x00FF8022U);
  p += 4;
  write_be16(prg, p, 0x4E73U);

  // INT3 handler at $0320:
  //   MOVE.W #$CAFE, $FF8024    (33FC CAFE 00FF 8024)
  //   RTE                       (4E73)
  p = 0x0320;
  write_be16(prg, p, 0x33FCU);
  p += 2;
  write_be16(prg, p, 0xCAFEU);
  p += 2;
  write_be32(prg, p, 0x00FF8024U);
  p += 4;
  write_be16(prg, p, 0x4E73U);

  // Main writes Comm Cmd 0 = $0041, enables INT2+INT3 masks on Sub, releases
  // SRES+SBRQ.
  ga.main_write16(0xA12010U, 0x0041U);
  ga.sub_write16(0xFF8032U, 0x000CU);  // Enable INT2 (bit 2) and INT3 (bit 3)
  ga.sub_write16(0xFF8030U, 0x0001U);  // INT3 timer = 1 * 384 sub cycles
  ga.main_write16(0xA12000U, 0x0001U); // SRES=1, SBRQ=0

  // Step Sub-68k for 200 cycles -> reads $0041, writes $0042 to Comm Stat 0.
  const int executed = sub.step_cycles(200);
  CHECK(executed >= 200);
  CHECK(ga.main_read16(0xA12020U) == 0x0042U);

  // Main triggers INT2 via IFL2 ($A12000 bit 8).
  ga.main_write16(0xA12000U, 0x0101U);
  sub.step_cycles(400);
  CHECK(ga.main_read16(0xA12022U) == 0xBEEFU);
  CHECK(ga.main_read16(0xA12024U) == 0xCAFEU);
}

TEST_CASE("GateArray CDC DMA transfers words to Word-RAM and PRG-RAM") {
  tessera::mcd::GateArray ga;
  // Configure CDC DMA to Word-RAM (dest=7) at DMA address $0010 (byte $0080).
  ga.sub_write16(0xFF8004U, 0x0700U);
  ga.sub_write16(0xFF800AU, 0x0010U);
  const std::array<std::uint16_t, 4> words = {0x1122U, 0x3344U, 0x5566U,
                                              0x7788U};
  ga.execute_cdc_dma(words);

  // Main owns Word-RAM in 2M mode -> verify at $200080.
  CHECK(ga.main_read16(0x200080U) == 0x1122U);
  CHECK(ga.main_read16(0x200086U) == 0x7788U);

  // Configure CDC DMA to PRG-RAM (dest=5) at DMA address $0200 (byte $1000).
  ga.sub_write16(0xFF8004U, 0x0500U);
  ga.sub_write16(0xFF800AU, 0x0200U);
  ga.execute_cdc_dma(words);
  CHECK(ga.sub_read16(0x001000U) == 0x1122U);
  CHECK(ga.sub_read16(0x001006U) == 0x7788U);
}
