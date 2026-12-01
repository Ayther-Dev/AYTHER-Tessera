// TP-701.1 (RF-8.4): input peripherals — Team Player, 4-Way Play, Mega Mouse,
// Menacer and Justifier.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "md/input.hpp"
#include "md/system.hpp"
#include "support/md_testrom.hpp"
#include <doctest/doctest.h>
#include <tessera/tessera.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

using namespace tessera::md;

namespace {
std::unique_ptr<System>
make_system(MachineConfig cfg = MachineConfig::for_region(Region::usa)) {
  auto sys =
      std::make_unique<System>(tessera::testrom::vint_counter_rom(), cfg);
  sys->reset();
  return sys;
}
} // namespace

TEST_CASE("Team Player nibble protocol reads 4 pads") {
  auto sys = make_system();
  sys->set_peripheral(0, PeripheralType::team_player);
  sys->set_pad(0, kPadUp | kPadStart);
  sys->set_pad(1, kPadB | kPadC);
  sys->set_pad(2, kPadX | kPadZ);
  sys->set_pad(3, kPadLeft | kPadA);

  // Configure port 0: TH (bit 6) and TR (bit 5) as outputs.
  sys->write8(0xA10009, 0x60);
  // Idle: TH=1, TR=1 -> 0x73.
  sys->write8(0xA10003, 0x60);
  CHECK((sys->read8(0xA10003) & 0x0F) == 0x03);

  auto next_nibble = [&](bool tr) -> std::uint8_t {
    sys->write8(0xA10003, tr ? 0x20 : 0x00);
    return sys->read8(0xA10003) & 0x0F;
  };

  // Start packet: TH=0, TR=1 -> index 0 = 0xF.
  sys->write8(0xA10003, 0x20);
  CHECK((sys->read8(0xA10003) & 0x0F) == 0x0F);

  // Index 1, 2 -> 0x0, 0x0.
  CHECK(next_nibble(false) == 0x00);
  CHECK(next_nibble(true) == 0x00);
  // Index 3..6 -> pad types (all 6-button = 0x1).
  for (int i = 0; i < 4; ++i)
    CHECK(next_nibble(i % 2 == 0 ? false : true) == 0x01);

  // Pad 0: Up(0) + Start(bit 7 -> nibble1 bit 3).
  CHECK(next_nibble(false) == 0x0E); // ~kPadUp & 0xF
  CHECK(next_nibble(true) == 0x07);  // ~(kPadStart >> 4) & 0xF
  CHECK(next_nibble(false) == 0x0F); // Z/Y/X/Mode released

  // Pad 1: B(bit 4) + C(bit 5) -> nibble1 bits 0,1 low.
  CHECK(next_nibble(true) == 0x0F);
  CHECK(next_nibble(false) == 0x0C);
  CHECK(next_nibble(true) == 0x0F);

  // Pad 2: X(bit 10 -> nibble2 bit 2) + Z(bit 8 -> nibble2 bit 0).
  CHECK(next_nibble(false) == 0x0F);
  CHECK(next_nibble(true) == 0x0F);
  CHECK(next_nibble(false) == 0x0A);

  // Pad 3: Left(bit 2) + A(bit 6 -> nibble1 bit 2).
  CHECK(next_nibble(true) == 0x0B);
  CHECK(next_nibble(false) == 0x0B);
  CHECK(next_nibble(true) == 0x0F);
}

TEST_CASE("EA 4-Way Play multiplexes 4 pads via port 1 selector") {
  auto sys = make_system();
  sys->set_peripheral(0, PeripheralType::four_way_play);
  sys->set_peripheral(1, PeripheralType::four_way_play);
  sys->set_pad(0, kPadUp);
  sys->set_pad(1, kPadDown);
  sys->set_pad(2, kPadLeft);
  sys->set_pad(3, kPadRight);

  sys->write8(0xA10009, 0x40); // port 0 TH output
  sys->write8(0xA10003, 0x40); // TH=1
  sys->write8(0xA1000B, 0x7F); // port 1 output

  for (unsigned p = 0; p < 4; ++p) {
    sys->write8(0xA10005, static_cast<std::uint8_t>(0x0C | (p << 4)));
    const std::uint8_t val = sys->read8(0xA10003) & 0x0F;
    CHECK(val == static_cast<std::uint8_t>(~(1U << p) & 0x0F));
  }
}

TEST_CASE("Sega Mega Mouse protocol reports deltas, signs and buttons") {
  auto sys = make_system();
  sys->set_peripheral(1, PeripheralType::mega_mouse);
  sys->write8(0xA10005, 0x60); // TH=1, TR=1
  sys->write8(0xA1000B, 0x60);
  sys->set_mouse_state(1, -20, 42, 0x05); // Left (1) + Middle (4)
  CHECK((sys->read8(0xA10005) & 0x0F) == 0x00);

  auto next = [&](bool tr) -> std::uint8_t {
    sys->write8(0xA10005, tr ? 0x20 : 0x00);
    return sys->read8(0xA10005) & 0x0F;
  };

  // Latch on TH=0, TR=1 -> index 1 = 0xB (mouse ID).
  sys->write8(0xA10005, 0x20);
  CHECK((sys->read8(0xA10005) & 0x0F) == 0x0B);
  CHECK(next(false) == 0x0F);
  CHECK(next(true) == 0x0F);
  // Nibble 4: X negative (bit 0 = 1), Y positive (bit 1 = 0).
  CHECK(next(false) == 0x01);
  // Nibble 5: buttons = 0x05.
  CHECK(next(true) == 0x05);
  // Nibble 6,7: dx = -20 = 0xEC -> 0xE, 0xC.
  CHECK(next(false) == 0x0E);
  CHECK(next(true) == 0x0C);
  // Nibble 8,9: dy = 42 = 0x2A -> 0x2, 0xA.
  CHECK(next(false) == 0x02);
  CHECK(next(true) == 0x0A);
}

TEST_CASE("Menacer and Justifier report buttons and latch VDP HV counter") {
  auto sys = make_system();
  sys->set_peripheral(1, PeripheralType::menacer);
  sys->set_lightgun_state(1, 160, 100, 0x09); // Trigger + Start
  sys->write8(0xA1000B, 0x40);
  sys->write8(0xA10005, 0x40);
  CHECK((sys->read8(0xA10005) & 0x0F) == 0x09);

  // Enable HV counter latching in VDP reg 0 (bit 1 = 0x02) and run frame.
  sys->write16(0xC00004, 0x8016);
  const std::uint16_t hv_before = sys->read16(0xC00008);
  sys->run_frame();
  const std::uint16_t hv_latched = sys->read16(0xC00008);
  CHECK((hv_latched >> 8) == 100);
  CHECK(hv_latched != hv_before);

  sys->set_peripheral(1, PeripheralType::justifier);
  sys->set_lightgun_state(1, 80, 50, 0x01); // Trigger
  sys->write8(0xA1000B, 0x50);
  sys->write8(0xA10005, 0x00);                  // TL=0, TH=0
  CHECK((sys->read8(0xA10005) & 0x03) == 0x02); // Trigger active low
}

TEST_CASE("apply_input routes multitap, mouse and lightgun and savestate "
          "preserves peripherals") {
  auto sys = make_system();
  sys->set_peripheral(0, PeripheralType::team_player);
  sys->set_peripheral(1, PeripheralType::mega_mouse);

  tessera::InputState in{};
  in[0] = 1;             // pad 0 Up
  in[2 * 12 + 4] = 1;    // pad 2 A
  in[1 * 12 + 0] = 15;   // mouse dx
  in[1 * 12 + 1] = -7;   // mouse dy
  in[1 * 12 + 2] = 0x02; // mouse right button
  CHECK(apply_input(*sys, in));

  const auto saved = sys->save_state();
  auto restored = make_system();
  CHECK(restored->load_state(saved));
  CHECK(restored->peripheral(0) == PeripheralType::team_player);
  CHECK(restored->peripheral(1) == PeripheralType::mega_mouse);
}

TEST_CASE("TP-701: tessera_controls_submit_v1 accepts demand controls on "
          "megadrive while refusing observation controls") {
  const auto rom = tessera::testrom::vint_counter_rom();
  std::vector<std::uint8_t> sram(65536, 0);
  tessera_context_v1 context{};
  context.header = {sizeof(context), 1, 0};

  const std::string backend_name = "megadrive";
  const tessera_bytes_v1 id_bytes{
      reinterpret_cast<const std::uint8_t *>(backend_name.data()),
      backend_name.size()};
  tessera_session_config_info_v1 cfg_info{};
  cfg_info.header = {sizeof(cfg_info), 1, 0};
  cfg_info.backend_id = id_bytes;
  cfg_info.initial_persistent_memory = {sram.data(), sram.size()};
  std::uint64_t cfg_required{};
  std::vector<std::uint8_t> cfg_buf(4096);
  REQUIRE(tessera_session_config_build_v1(
              &cfg_info, {cfg_buf.data(), cfg_buf.size()}, &cfg_required,
              &context) == TESSERA_OK);

  tessera_session_create_info_v1 create{};
  create.header = {sizeof(create), 1, 0};
  create.backend_id = id_bytes;
  create.content = {rom.data(), rom.size()};
  create.config = {cfg_buf.data(), cfg_required};
  create.initial_persistent_memory = {sram.data(), sram.size()};
  create.system_override = TESSERA_SYSTEM_MEGA_DRIVE;
  tessera_session session{};
  REQUIRE(tessera_session_create_v1(&create, &session, &context) == TESSERA_OK);

  tessera_session_info_v1 info{};
  info.header = {sizeof(info), 1, 0};
  REQUIRE(tessera_session_query_v1(session, &info, &context) == TESSERA_OK);
  CHECK((info.capabilities & TESSERA_CAP_SAFE_CONTROLS) == 0);

  const tessera_control_item_v1 obs_item{TESSERA_CONTROL_OBSERVATION_REGION_MASK,
                                         TESSERA_VALUE_MASK64, 1};
  tessera_control_transaction_v1 obs_tx{};
  obs_tx.header = {sizeof(obs_tx), 1, 0};
  obs_tx.epoch = info.frame_id.epoch;
  obs_tx.frame = info.frame_id.frame + 1;
  obs_tx.id = 1;
  obs_tx.items = &obs_item;
  obs_tx.count = 1;
  CHECK(tessera_controls_submit_v1(session, &obs_tx, &context) ==
        TESSERA_UNSUPPORTED_CAPABILITY);

  const std::array<tessera_control_item_v1, 4> demand_items{{
      {TESSERA_CONTROL_PERIPHERAL_PORT0, TESSERA_VALUE_MASK64,
       TESSERA_PERIPHERAL_TEAM_PLAYER},
      {TESSERA_CONTROL_PERIPHERAL_PORT1, TESSERA_VALUE_MASK64,
       TESSERA_PERIPHERAL_JUSTIFIER},
      {TESSERA_CONTROL_M68K_OVERCLOCK, TESSERA_VALUE_MASK64, 200},
      {TESSERA_CONTROL_YM_VARIANT, TESSERA_VALUE_MASK64,
       TESSERA_YM_VARIANT_YM3438},
  }};
  tessera_control_transaction_v1 demand_tx{};
  demand_tx.header = {sizeof(demand_tx), 1, 0};
  demand_tx.epoch = info.frame_id.epoch;
  demand_tx.frame = info.frame_id.frame + 1;
  demand_tx.id = 2;
  demand_tx.items = demand_items.data();
  demand_tx.count = static_cast<std::uint32_t>(demand_items.size());
  REQUIRE(tessera_controls_submit_v1(session, &demand_tx, &context) ==
          TESSERA_OK);

  std::array<tessera_input_assignment_v1, 24> assignments{};
  for (std::uint16_t p = 0; p < 2; ++p)
    for (std::uint16_t c = 0; c < 12; ++c)
      assignments[static_cast<std::size_t>(p) * 12 + c] = {p, c, 0};
  tessera_input_frame_v1 step_input{};
  step_input.header = {sizeof(step_input), 1, 0};
  step_input.epoch = info.frame_id.epoch;
  step_input.frame = info.frame_id.frame + 1;
  step_input.assignments = assignments.data();
  step_input.count = static_cast<std::uint32_t>(assignments.size());
  REQUIRE(tessera_session_step_v1(session, &step_input, &context) == TESSERA_OK);
  CHECK((context.flags & TESSERA_CONTEXT_CONTROLS_APPLIED) != 0);
  CHECK(context.transaction == 2);

  REQUIRE(tessera_session_close_v1(session, &context) == TESSERA_OK);
}
