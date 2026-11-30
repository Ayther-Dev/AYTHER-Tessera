#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "md/md_backend.hpp"
#include "md/pico.hpp"
#include "md/system.hpp"
#include "systems/system_detector.hpp"
#include "tessera/tessera.h"
#include "tessera/tessera_observation.h"

#include <algorithm>
#include <array>
#include <vector>

namespace {

std::vector<std::uint8_t> make_pico_rom() {
  std::vector<std::uint8_t> rom(0x2000, 0x00);
  // 68000 vectors: SP=$00FFFE00, PC=$00000200
  rom[0] = 0x00; rom[1] = 0xFF; rom[2] = 0xFE; rom[3] = 0x00;
  rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;
  const std::string hdr = "SEGA PICO       ";
  std::copy(hdr.begin(), hdr.end(), rom.begin() + 0x100);
  rom[0x1A4] = 0x00; rom[0x1A5] = 0x00; rom[0x1A6] = 0x1F; rom[0x1A7] = 0xFF;
  rom[0x1F0] = 'U';
  // At $0200: BRA.S -2
  rom[0x0200] = 0x60; rom[0x0201] = 0xFE;
  return rom;
}

} // namespace

TEST_CASE("Sega Pico tablet coordinates, page selector and uPD7759 ADPCM") {
  const auto rom = make_pico_rom();
  CHECK(tessera::md::is_pico_rom(rom));

  const auto det = tessera::SystemDetector::detect(
      tessera::wire::View{rom.data(), rom.size()}, TESSERA_SYSTEM_NONE);
  CHECK(det.status == TESSERA_OK);
  CHECK(det.info.system == TESSERA_SYSTEM_PICO);

  tessera::md::System sys(rom, tessera::md::MachineConfig::for_region(
                                   tessera::md::Region::usa));
  REQUIRE(sys.pico().present());

  // Tablet coordinates & pen_down
  sys.pico().set_pen(0x0123U, 0x00ABU, true);
  CHECK(sys.bus().read8(0x800005U) == 0x01U);
  CHECK(sys.bus().read8(0x800007U) == 0x23U);
  CHECK(sys.bus().read8(0x800009U) == 0x00U);
  CHECK(sys.bus().read8(0x80000BU) == 0xABU);
  CHECK((sys.bus().read8(0x800003U) & 0x80U) == 0x00U); // pen_down bit active-low

  // Book page selector (0..6 -> bitmask)
  sys.pico().set_page(3);
  CHECK(sys.bus().read8(0x80000DU) == 0x07U);
  sys.pico().set_page(6);
  CHECK(sys.bus().read8(0x80000DU) == 0x3FU);

  // Feed uPD7759 ADPCM bytes -> mixed audio becomes non-zero
  for (int i = 0; i < 16; ++i) {
    sys.bus().write8(0x800010U, 0x77U);
  }
  sys.run_frame();
  const auto aud = sys.audio();
  CHECK(std::any_of(aud.begin(), aud.end(),
                    [](std::int16_t s) { return s != 0; }));
}

TEST_CASE("Sega Pico observation surface and deterministic savestate") {
  const auto rom = make_pico_rom();
  std::vector<std::uint8_t> mem(65536, 0);
  auto backend = tessera::md::make_backend(
      "pico", tessera::wire::View{rom.data(), rom.size()},
      tessera::wire::View{mem.data(), mem.size()});

  CHECK(backend->backend_id() == "pico");
  CHECK(backend->system() == TESSERA_SYSTEM_PICO);

  auto *obs = backend->observation();
  REQUIRE(obs != nullptr);
  CHECK(obs->set_subscriptions(TESSERA_OBS_SUB_FRAME_HASH |
                               TESSERA_OBS_SUB_VDP_MEMORY |
                               TESSERA_OBS_SUB_AUDIO_EVENTS));

  tessera::InputState inputs{};
  backend->step(inputs);
  backend->step(inputs);

  std::array<std::uint8_t, 56> hash_buf{};
  const std::int32_t rc =
      obs->read_region(TESSERA_OBS_REGION_FRAME_HASH, 0, hash_buf);
  CHECK(rc == TESSERA_OK);

  // Savestate round-trip across instances
  const auto state = backend->machine_record();
  auto backend2 = tessera::md::make_backend(
      "pico", tessera::wire::View{rom.data(), rom.size()},
      tessera::wire::View{mem.data(), mem.size()});
  backend2->restore_record(state, backend->frame(), inputs);
  backend->step(inputs);
  backend2->step(inputs);
  CHECK(backend2->pixels() == backend->pixels());
  CHECK(backend2->pcm() == backend->pcm());
  CHECK(backend2->machine_record() == backend->machine_record());
}
