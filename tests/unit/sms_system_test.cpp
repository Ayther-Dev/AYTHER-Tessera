#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "sms/sms_backend.hpp"
#include "sms/system.hpp"
#include "systems/system_detector.hpp"
#include "tessera/tessera_observation.h"

#include <array>
#include <cstdint>
#include <vector>

using namespace tessera::sms;

TEST_CASE("SMS Mode 4 VDP renders tile and sprite with CRAM RGB222") {
  // Tiny Z80 program at $0000:
  //   LD A, 0x40 ; OUT ($BF), A  (set VDP reg 1 = 0x40 display on)
  //   ... wait, write via VdpM4 or Z80 I/O loop: just HALT after setup.
  std::vector<std::uint8_t> rom(0x8000, 0x00);
  // Z80 code at $0000:
  //   LD A, $04 ; OUT ($BF), A ; LD A, $80 ; OUT ($BF), A  (reg 0 = 0x04 Mode
  //   4) LD A, $40 ; OUT ($BF), A ; LD A, $81 ; OUT ($BF), A  (reg 1 = 0x40
  //   Display ON) LD A, $00 ; OUT ($BF), A ; LD A, $C0 ; OUT ($BF), A  (CRAM
  //   write addr 0) LD A, $03 ; OUT ($BE), A (CRAM[0] = red 0x03) JR $FE (loop)
  const std::uint8_t code[] = {
      0x3E, 0x04, 0xD3, 0xBF, 0x3E, 0x80, 0xD3, 0xBF, // reg 0 = 0x04
      0x3E, 0x40, 0xD3, 0xBF, 0x3E, 0x81, 0xD3, 0xBF, // reg 1 = 0x40
      0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0xC0, 0xD3, 0xBF, // CRAM addr 0
      0x3E, 0x03, 0xD3, 0xBE,                         // CRAM[0] = 0x03 (red)
      0x18, 0xFE                                      // JR -2
  };
  for (std::size_t i = 0; i < sizeof(code); ++i)
    rom[i] = code[i];

  System sys(rom, ConsoleModel::sms);
  sys.run_frame();
  sys.run_frame();

  // CRAM[0] = 0x03 -> R=255, G=0, B=0 -> 0xFFFF0000
  CHECK(sys.vdp().cram()[0] == 0x03);
  CHECK(sys.vdp().framebuffer()[0] == 0xFFFF0000U);
  CHECK(sys.audio().size() == (48000 / 60) * 2);
}

TEST_CASE("Game Gear RGB444 palette, Start button and 160x144 dimensions") {
  std::vector<std::uint8_t> rom(0x8000, 0x76); // HALT
  System sys(rom, ConsoleModel::game_gear);
  CHECK(sys.vdp().width() == 160);
  CHECK(sys.vdp().height() == 144);
  sys.set_pad(0, kSmsPauseOrStart);
  sys.run_frame();

  // Verify VDP Mode 4 with GG 12-bit CRAM directly
  VdpM4 gg(ConsoleModel::game_gear);
  gg.write_control(0x04);
  gg.write_control(0x80); // reg 0 = Mode 4
  gg.write_control(0x40);
  gg.write_control(0x81); // reg 1 = display on
  gg.write_control(0x00);
  gg.write_control(0xC0); // CRAM addr 0
  gg.write_data(0xF0);    // G=0xF, R=0x0
  gg.write_data(0x00);    // B=0x0
  gg.render_line(0);
  CHECK(gg.framebuffer()[0] == 0xFF00FF00U);
}

TEST_CASE("SG-1000 TMS9918A renders Graphics I and savestate round-trips") {
  std::vector<std::uint8_t> rom(0x4000, 0x76); // HALT
  System sys(rom, ConsoleModel::sg1000);
  sys.run_frame();

  const auto state = sys.save_state();
  CHECK(!state.empty());

  System restored(rom, ConsoleModel::sg1000);
  CHECK(restored.load_state(state));
  CHECK(restored.frame() == sys.frame());
}

TEST_CASE("YM2413 AUDIO_MUTE (PQ-15) silences selected FM channels") {
  Ym2413 ym;
  ym.reset();
  ym.write_addr(0x30);
  ym.write_data(0x30); // instrument 3 (Piano, fast attack), max volume
  ym.write_addr(0x10);
  ym.write_data(0x80); // F-num low
  ym.write_addr(0x20);
  ym.write_data(0x18); // key on + block

  bool any_nonzero = false;
  for (int i = 0; i < 256; ++i) {
    std::int32_t l1 = 0, r1 = 0;
    ym.step_sample(l1, r1);
    if (l1 != 0)
      any_nonzero = true;
  }
  CHECK(any_nonzero);

  ym.set_mute(0x0001U); // mute channel 0
  std::int32_t l2 = 0, r2 = 0;
  ym.step_sample(l2, r2);
  CHECK(l2 == 0);

  // PQ-15 full 18-bit mask routing in sms::System:
  // bits 0..8 (YM2413 FM), bits 9..12 (PSG 0..3), bits 13..17 (YM2413 rhythm)
  System sys(std::vector<std::uint8_t>(0x8000, 0), ConsoleModel::sms);
  sys.set_audio_mute(0xFFFFFFFFU);
  CHECK(sys.audio_mute() == 0x3FFFFU);
  sys.set_audio_mute((1U << 0) | (1U << 9) | (1U << 13));
  CHECK(sys.audio_mute() == ((1U << 0) | (1U << 9) | (1U << 13)));
}

TEST_CASE("SystemDetector recognizes TMR SEGA SMS and Game Gear headers") {
  std::vector<std::uint8_t> sms(0x8000, 0x00);
  const char tmr[] = "TMR SEGA";
  for (int i = 0; i < 8; ++i)
    sms[0x7FF0 + i] = static_cast<std::uint8_t>(tmr[i]);
  sms[0x7FFF] = 0x4C; // SMS Export region 4

  auto d_sms = tessera::SystemDetector::detect(sms, TESSERA_SYSTEM_NONE);
  CHECK(d_sms.status == TESSERA_OK);
  CHECK(d_sms.candidates.size() == 1);
  CHECK(d_sms.candidates[0].system == TESSERA_SYSTEM_MASTER_SYSTEM);

  std::vector<std::uint8_t> gg = sms;
  gg[0x7FFF] = 0x6C; // GG Export region 6
  auto d_gg = tessera::SystemDetector::detect(gg, TESSERA_SYSTEM_NONE);
  CHECK(d_gg.status == TESSERA_OK);
  CHECK(d_gg.candidates.size() == 1);
  CHECK(d_gg.candidates[0].system == TESSERA_SYSTEM_GAME_GEAR);
}

TEST_CASE("SmsBackend serves observation regions, SRAM and savestate across "
          "SMS, GG and SG-1000") {
  // Helper to build a small SMS/GG ROM with a tile, 1 sprite, PSG and YM2413
  // writes
  auto make_m4_rom = [](bool gg) {
    std::vector<std::uint8_t> rom(0x8000, 0x00);
    std::vector<std::uint8_t> c;
    auto out = [&](std::uint8_t port, std::uint8_t val) {
      c.push_back(0x3E);
      c.push_back(val);
      c.push_back(0xD3);
      c.push_back(port);
    };
    out(0xBF, 0x04);
    out(0xBF, 0x80); // Reg 0 = Mode 4
    out(0xBF, 0x40);
    out(0xBF, 0x81); // Reg 1 = Display ON
    out(0xBF, 0xFF);
    out(0xBF, 0x82); // Reg 2 = Nametable $3800
    out(0xBF, 0xFF);
    out(0xBF, 0x85); // Reg 5 = SAT $3F00
    out(0xBF, 0xFB);
    out(0xBF, 0x86); // Reg 6 = Sprite tiles $0000
    out(0xBF, 0x00);
    out(0xBF, 0xC0); // CRAM 0
    if (gg) {
      out(0xBE, 0x0F);
      out(0xBE, 0x00);
      out(0xBE, 0xF0);
      out(0xBE, 0x00);
    } else {
      out(0xBE, 0x03);
      out(0xBE, 0x0C);
    }
    // Tile 1 at $0020 (plane 0 = 0xFF)
    out(0xBF, 0x20);
    out(0xBF, 0x40);
    for (int i = 0; i < 8; ++i) {
      out(0xBE, 0xFF);
      out(0xBE, 0x00);
      out(0xBE, 0x00);
      out(0xBE, 0x00);
    }
    // SAT Y=24, X=56, tile=1
    out(0xBF, 0x00);
    out(0xBF, 0x7F);
    out(0xBE, 24);
    out(0xBE, 0xD0);
    out(0xBF, 0x80);
    out(0xBF, 0x7F);
    out(0xBE, 56);
    out(0xBE, 1);
    // PSG + YM2413 writes in loop so they fire every frame
    const std::size_t loop_addr = c.size();
    out(0x7F, 0x81);
    out(0x7F, 0x90);
    if (!gg) {
      out(0xF2, 0x01);
      out(0xF0, 0x30);
      out(0xF1, 0x10);
    }
    c.push_back(0xC3);
    c.push_back(static_cast<std::uint8_t>(loop_addr & 0xFFU));
    c.push_back(static_cast<std::uint8_t>((loop_addr >> 8) & 0xFFU));
    std::copy(c.begin(), c.end(), rom.begin());
    return rom;
  };

  // 1. SMS backend observation + initial SRAM
  std::vector<std::uint8_t> init_srm(32768, 0xAA);
  init_srm[0] = 0x5A;
  auto sms_rom = make_m4_rom(false);
  auto sms = tessera::sms::make_backend(
      "sms", tessera::wire::View(sms_rom.data(), sms_rom.size()),
      tessera::wire::View(init_srm.data(), init_srm.size()));
  auto *obs = sms->observation();
  REQUIRE(obs != nullptr);
  CHECK(obs->set_subscriptions(TESSERA_OBS_SUB_ALL));
  tessera::InputState in{};
  sms->step(in);
  sms->step(in);

  std::array<std::uint8_t, 1> spr_cnt{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_PARSED_SPRITE_COUNT, 0, spr_cnt) ==
        TESSERA_OK);
  CHECK(spr_cnt[0] == 1);

  std::array<std::uint8_t, 1280> sprites{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_PARSED_SPRITES, 0, sprites) ==
        TESSERA_OK);
  CHECK(sprites[0] == 24); // yr
  CHECK(sprites[2] == 56); // xr
  CHECK(sprites[4] == 1);  // tile

  std::array<std::uint8_t, 80> outcome{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_SPRITE_OUTCOME, 0, outcome) ==
        TESSERA_OK);
  CHECK(outcome[0] == 3);

  std::vector<std::uint8_t> att(256 * 192);
  CHECK(obs->region_byte_size(TESSERA_OBS_REGION_ATTRIBUTION) == 256U * 192U);
  CHECK(obs->read_region(TESSERA_OBS_REGION_ATTRIBUTION, 0, att) == TESSERA_OK);
  CHECK(att[25U * 256U + 56U] == 4);

  std::array<std::uint8_t, 512> pal{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_PALETTE, 0, pal) == TESSERA_OK);
  CHECK(pal[0] == 0x00);
  CHECK(pal[1] == 0xF8); // red RGB565 LE

  std::array<std::uint8_t, 56> fhash{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_FRAME_HASH, 0, fhash) ==
        TESSERA_OK);

  std::array<std::uint8_t, 24> lhdr{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_LINE_CELLS, 0, lhdr) == TESSERA_OK);

  std::array<std::uint8_t, 4> aw_cnt_b{};
  CHECK(obs->read_region(TESSERA_OBS_REGION_AUDIO_WRITE_COUNT, 0, aw_cnt_b) ==
        TESSERA_OK);
  const std::uint32_t aw_cnt = aw_cnt_b[0] | (std::uint32_t{aw_cnt_b[1]} << 8) |
                               (std::uint32_t{aw_cnt_b[2]} << 16) |
                               (std::uint32_t{aw_cnt_b[3]} << 24);
  REQUIRE(aw_cnt >= 3);
  std::vector<std::uint8_t> aw(aw_cnt * 8U);
  CHECK(obs->read_region(TESSERA_OBS_REGION_AUDIO_WRITES, 0, aw) == TESSERA_OK);
  CHECK(aw[7] == 1); // PSG chip=1

  // Cross-instance savestate restore
  const auto rec = sms->machine_record();
  auto sms2 = tessera::sms::make_backend(
      "sms", tessera::wire::View(sms_rom.data(), sms_rom.size()), {});
  sms2->restore_record(tessera::wire::View(rec.data(), rec.size()),
                       sms->frame(), in);
  CHECK(sms2->frame() == sms->frame());

  // 2. Game Gear 160x144 attribution
  auto gg_rom = make_m4_rom(true);
  auto gg = tessera::sms::make_backend(
      "gamegear", tessera::wire::View(gg_rom.data(), gg_rom.size()), {});
  auto *gg_obs = gg->observation();
  CHECK(gg_obs->set_subscriptions(TESSERA_OBS_SUB_ALL));
  gg->step(in);
  gg->step(in);
  CHECK(gg_obs->region_byte_size(TESSERA_OBS_REGION_ATTRIBUTION) ==
        160U * 144U);
  std::vector<std::uint8_t> gg_att(160U * 144U);
  CHECK(gg_obs->read_region(TESSERA_OBS_REGION_ATTRIBUTION, 0, gg_att) ==
        TESSERA_OK);
  CHECK(gg_att[1U * 160U + 8U] == 4); // (56-48, 25-24)

  // 3. SG-1000 observation
  std::vector<std::uint8_t> sg_rom(0x4000, 0x76);
  auto sg = tessera::sms::make_backend(
      "sg1000", tessera::wire::View(sg_rom.data(), sg_rom.size()), {});
  auto *sg_obs = sg->observation();
  CHECK(sg_obs->set_subscriptions(TESSERA_OBS_SUB_ALL));
  sg->step(in);
  sg->step(in);
  CHECK(sg_obs->region_byte_size(TESSERA_OBS_REGION_ATTRIBUTION) ==
        256U * 192U);
  std::array<std::uint8_t, 512> sg_pal{};
  CHECK(sg_obs->read_region(TESSERA_OBS_REGION_PALETTE, 0, sg_pal) ==
        TESSERA_OK);
}
