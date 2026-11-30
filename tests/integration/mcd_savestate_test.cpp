#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "mcd/bios.hpp"
#include "mcd/disc_image.hpp"
#include "mcd/mcd_system.hpp"
#include "tessera/tessera.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace {

std::vector<std::uint8_t> make_synth_bios() {
  std::vector<std::uint8_t> bios(tessera::mcd::kBiosSizeBytes, 0);
  // SP = $00FFFE00, PC = $00000200
  bios[0] = 0x00;
  bios[1] = 0xFF;
  bios[2] = 0xFE;
  bios[3] = 0x00;
  bios[4] = 0x00;
  bios[5] = 0x00;
  bios[6] = 0x02;
  bios[7] = 0x00;
  const std::string sig = "SEGA MEGA DRIVE ";
  std::copy(sig.begin(), sig.end(), bios.begin() + 0x100);
  bios[0x1F0] = 'U';
  // At $0200: BRA.S -2 (infinite loop)
  bios[0x0200] = 0x60;
  bios[0x0201] = 0xFE;
  return bios;
}

tessera::mcd::DiscImage make_synth_disc() {
  std::vector<std::uint8_t> iso(2048 * 4, 0);
  const std::string hdr = "SEGADISCSYSTEM  SAVESTATE";
  std::copy(hdr.begin(), hdr.end(), iso.begin());
  tessera::mcd::DiscImage disc;
  REQUIRE(disc.load_from_bytes(iso, "synth.iso").ok);
  return disc;
}

} // namespace

TEST_CASE("Mega-CD savestate restores full state deterministically across "
          "instances") {
  const auto bios = make_synth_bios();
  const auto cfg =
      tessera::md::MachineConfig::for_region(tessera::md::Region::usa);

  auto sys_a =
      std::make_unique<tessera::mcd::McdSystem>(bios, make_synth_disc(), cfg);

  // Mutate state across all Mega-CD subsystems before checkpointing:
  // 1. Write Sub-CPU program & release reset
  sys_a->gate_array().main_write16(0xA12010U, 0x1234U);
  sys_a->gate_array().sub_write16(0xFF8020U, 0x5678U);
  // 2. Write RF5C164 Wave RAM & enable channel 0
  sys_a->pcm().write(0x000FU, 0x80U); // CTRL: EN=1
  sys_a->pcm().write(0x2001U, 0xC0U);
  sys_a->pcm().write(0x0001U, 0x80U); // ENV
  sys_a->pcm().write(0x0011U, 0xFEU); // Channel 0 ON
  // 3. Mutate BuRAM
  sys_a->buram().write_internal(0x0001U, 0x7EU);
  // 4. Advance 5 frames
  for (int i = 0; i < 5; ++i) {
    sys_a->run_frame();
  }

  const auto snapshot = sys_a->save_state();
  REQUIRE_FALSE(snapshot.empty());

  // Advance sys_a 5 more frames
  for (int i = 0; i < 5; ++i) {
    sys_a->run_frame();
  }

  // Create a fresh McdSystem (cross-process simulation) and restore snapshot
  auto sys_b =
      std::make_unique<tessera::mcd::McdSystem>(bios, make_synth_disc(), cfg);
  REQUIRE(sys_b->restore_state(snapshot));
  for (int i = 0; i < 5; ++i) {
    sys_b->run_frame();
  }

  CHECK(sys_b->save_state() == sys_a->save_state());
  CHECK(sys_b->frame_pixels() == sys_a->frame_pixels());
  CHECK(std::equal(sys_b->audio().begin(), sys_b->audio().end(),
                   sys_a->audio().begin(), sys_a->audio().end()));
  CHECK(sys_b->buram().internal_bytes()[0] == 0x7EU);
  CHECK(sys_b->gate_array().main_comm_cmd(0) == 0x1234U);
  CHECK(sys_b->gate_array().sub_comm_stat(0) == 0x5678U);
}

TEST_CASE(
    "Mega-CD C ABI rejects missing or invalid BIOS with explicit status") {
  std::vector<std::uint8_t> iso(2048 * 2, 0);
  const std::string hdr = "SEGADISCSYSTEM  BIOSCHECK";
  std::copy(hdr.begin(), hdr.end(), iso.begin());

  tessera_bytes_v1 content{iso.data(), iso.size()};
  tessera_bytes_v1 empty_mem{nullptr, 0};

  tessera_context_v1 ctx{};
  ctx.header = {sizeof(ctx), TESSERA_ABI_MAJOR, 0};

  // Config for "megacd" with empty memory -> TESSERA_BIOS_MISSING (-30)
  const char *id = "megacd";
  tessera_session_config_info_v1 cfg{};
  cfg.header = {sizeof(cfg), TESSERA_ABI_MAJOR, 0};
  cfg.backend_id = {reinterpret_cast<const std::uint8_t *>(id), 6};
  cfg.initial_persistent_memory = empty_mem;

  std::uint64_t req = 0;
  REQUIRE(tessera_session_config_build_v1(&cfg, {nullptr, 0}, &req, &ctx) ==
          TESSERA_BUFFER_TOO_SMALL);
  std::vector<std::uint8_t> cfg_bytes(req);
  REQUIRE(tessera_session_config_build_v1(&cfg,
                                          {cfg_bytes.data(), cfg_bytes.size()},
                                          &req, &ctx) == TESSERA_OK);

  tessera_session_create_info_v1 info{};
  info.header = {sizeof(info), TESSERA_ABI_MAJOR, 0};
  info.backend_id = cfg.backend_id;
  info.content = content;
  info.config = {cfg_bytes.data(), cfg_bytes.size()};
  info.initial_persistent_memory = empty_mem;
  info.system_override = TESSERA_SYSTEM_MEGA_CD;

  tessera_session sess = 0;
  const tessera_status st = tessera_session_create_v1(&info, &sess, &ctx);
  CHECK(st == TESSERA_BIOS_MISSING);
  CHECK(sess == 0);
}
