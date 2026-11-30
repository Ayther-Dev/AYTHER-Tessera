// TP-701.2 (RF-8.4): 68000 overclock option per session with deterministic
// savestate and replay.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "md/system.hpp"
#include "support/md_testrom.hpp"
#include <doctest/doctest.h>

#include <memory>

using namespace tessera::md;

namespace {
// Small 68000 ROM that increments a 32-bit counter at $FF0000 in a tight loop.
std::vector<std::uint8_t> counter_loop_rom() {
  using namespace tessera::testrom;
  std::vector<std::uint8_t> rom(0x400, 0);
  // Reset SP = $00FF8000, PC = $000200.
  put32(rom, 0x000, 0x00FF8000);
  put32(rom, 0x004, 0x00000200);
  for (std::uint32_t v = 0x08; v < 0x200; v += 4)
    put32(rom, v, 0x00000220);
  std::memcpy(&rom[0x100], "SEGA MEGA DRIVE ", 16);

  // $200: addq.l #1, ($FF0000).l ; bra.s $200
  put16(rom, 0x200, 0x52B9);
  put32(rom, 0x202, 0x00FF0000);
  put16(rom, 0x206, 0x60F8);
  // $220: rte
  put16(rom, 0x220, 0x4E73);
  return rom;
}

std::uint32_t read_ram_counter(const System &sys) {
  const auto ram = sys.work_ram();
  return (std::uint32_t{ram[0]} << 24) | (std::uint32_t{ram[1]} << 16) |
         (std::uint32_t{ram[2]} << 8) | std::uint32_t{ram[3]};
}
} // namespace

TEST_CASE("68000 overclock scales CPU throughput without altering frame rate") {
  auto rom = counter_loop_rom();
  auto normal =
      std::make_unique<System>(rom, MachineConfig::for_region(Region::usa));
  normal->reset();
  normal->run_frame();
  const std::uint32_t count_100 = read_ram_counter(*normal);

  auto cfg = MachineConfig::for_region(Region::usa);
  cfg.m68k_overclock_pct = 200;
  auto fast = std::make_unique<System>(rom, cfg);
  fast->reset();
  fast->run_frame();
  const std::uint32_t count_200 = read_ram_counter(*fast);

  CHECK(count_100 > 100);
  CHECK(count_200 > count_100 * 18 / 10);
  CHECK(fast->audio().size() == normal->audio().size());
  CHECK(fast->renderer().frame().size() == normal->renderer().frame().size());
}

TEST_CASE("overclocked session savestate and restore are deterministic") {
  auto rom = counter_loop_rom();
  auto sys_a =
      std::make_unique<System>(rom, MachineConfig::for_region(Region::usa));
  sys_a->reset();
  sys_a->run_frame();
  sys_a->set_m68k_overclock(250);
  sys_a->run_frame();

  const auto state = sys_a->save_state();

  auto sys_b =
      std::make_unique<System>(rom, MachineConfig::for_region(Region::usa));
  sys_b->reset();
  CHECK(sys_b->load_state(state));
  CHECK(sys_b->m68k_overclock() == 250);

  for (int f = 0; f < 4; ++f) {
    sys_a->run_frame();
    sys_b->run_frame();
    CHECK(read_ram_counter(*sys_a) == read_ram_counter(*sys_b));
    CHECK(sys_a->renderer().frame() == sys_b->renderer().frame());
    CHECK(std::equal(sys_a->audio().begin(), sys_a->audio().end(),
                     sys_b->audio().begin(), sys_b->audio().end()));
  }
}
