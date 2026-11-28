#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "domain/wire.hpp"
#include "persistence/state_format.hpp"
#include "support/fx01.hpp"
#include <doctest/doctest.h>
#include <picosha2.h>
#include <tessera/tessera.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_MEGADRIVE
#define TESSERA_MEGADRIVE 0
#endif
#ifndef TESSERA_SMS
#define TESSERA_SMS 0
#endif
#ifndef TESSERA_CLOWN_REFERENCE
#define TESSERA_CLOWN_REFERENCE 0
#endif

namespace {

template <class T> T initialized() {
  T value{};
  value.header = {sizeof(T), 1, 0};
  return value;
}

std::vector<std::uint8_t> build_config(std::string_view id,
                                       const std::vector<std::uint8_t> &mem,
                                       tessera_status *out_status = nullptr) {
  auto info = initialized<tessera_session_config_info_v1>();
  info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                     id.size()};
  info.initial_persistent_memory = {mem.empty() ? nullptr : mem.data(),
                                    mem.size()};
  auto ctx = initialized<tessera_context_v1>();
  std::uint64_t required = 0;
  const auto q =
      tessera_session_config_build_v1(&info, {nullptr, 0}, &required, &ctx);
  if (out_status)
    *out_status = q;
  REQUIRE(q == TESSERA_BUFFER_TOO_SMALL);
  std::vector<std::uint8_t> config(required);
  const auto st = tessera_session_config_build_v1(
      &info, {config.data(), config.size()}, &required, &ctx);
  if (out_status)
    *out_status = st;
  REQUIRE(st == TESSERA_OK);
  return config;
}

std::vector<std::uint8_t> load_file(const char *path) {
  std::ifstream input(path, std::ios::binary);
  REQUIRE(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> make_sms_rom(std::uint8_t region_byte) {
  std::vector<std::uint8_t> rom(0x8000, 0x00);
  const char tmr[] = "TMR SEGA";
  for (std::size_t i = 0; i < 8; ++i)
    rom[0x7FF0 + i] = static_cast<std::uint8_t>(tmr[i]);
  rom[0x7FFF] = region_byte;
  return rom;
}

std::array<std::uint8_t, 32> sha256_bytes(const std::vector<std::uint8_t> &v) {
  std::array<std::uint8_t, 32> digest{};
  picosha2::hash256(v.begin(), v.end(), digest.begin(), digest.end());
  return digest;
}

void verify_config_sha_in_state_and_checkpoint(
    tessera_session session, const std::vector<std::uint8_t> &config) {
  const auto expected_sha = sha256_bytes(config);
  auto ctx = initialized<tessera_context_v1>();

  // Canonical state
  std::uint64_t state_req = 0;
  REQUIRE(tessera_state_export_canonical_v1(session, {nullptr, 0}, &state_req,
                                            &ctx) == TESSERA_BUFFER_TOO_SMALL);
  std::vector<std::uint8_t> state_bytes(state_req);
  REQUIRE(tessera_state_export_canonical_v1(
              session, {state_bytes.data(), state_bytes.size()}, &state_req,
              &ctx) == TESSERA_OK);
  const auto state_it = std::search(state_bytes.begin(), state_bytes.end(),
                                    expected_sha.begin(), expected_sha.end());
  CHECK(state_it != state_bytes.end());

  // Checkpoint
  std::uint64_t cp_req = 0;
  REQUIRE(tessera_checkpoint_export_v1(session, {nullptr, 0}, &cp_req, &ctx) ==
          TESSERA_BUFFER_TOO_SMALL);
  std::vector<std::uint8_t> cp_bytes(cp_req);
  REQUIRE(tessera_checkpoint_export_v1(session,
                                       {cp_bytes.data(), cp_bytes.size()},
                                       &cp_req, &ctx) == TESSERA_OK);
  const auto decoded = tessera::persistence::decode_checkpoint(cp_bytes);
  const auto cp_it = std::search(decoded.state.begin(), decoded.state.end(),
                                 expected_sha.begin(), expected_sha.end());
  CHECK(cp_it != decoded.state.end());
}

} // namespace

TEST_CASE("T-CREATE-1: synthetic backends create and record config_sha256") {
  const auto mem = fx01::memory();
  for (const auto &[id, profile] :
       {std::pair<std::string_view, unsigned>{"synthetic.minimal", 1U},
        std::pair<std::string_view, unsigned>{"synthetic.complete", 2U}}) {
    CAPTURE(id);
    const auto rom = fx01::content(profile);
    const auto cfg = build_config(id, mem);
    auto info = initialized<tessera_session_create_info_v1>();
    info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                       id.size()};
    info.content = {rom.data(), rom.size()};
    info.config = {cfg.data(), cfg.size()};
    info.initial_persistent_memory = {mem.data(), mem.size()};
    auto ctx = initialized<tessera_context_v1>();
    tessera_session session = 0;
    REQUIRE(tessera_session_create_v1(&info, &session, &ctx) == TESSERA_OK);

    // Trace binds and replays only if its config_sha256 matches the session.
    const std::array<unsigned, 1> masks{0};
    const auto trace = fx01::trace(rom, cfg, masks);
    REQUIRE(tessera_session_bind_trace_v1(session, fx01::view(trace), &ctx) ==
            TESSERA_OK);
    REQUIRE(tessera_session_replay_next_v1(session, &ctx) == TESSERA_OK);

    verify_config_sha_in_state_and_checkpoint(session, cfg);
    REQUIRE(tessera_session_close_v1(session, &ctx) == TESSERA_OK);
  }
}

#if TESSERA_MEGADRIVE
TEST_CASE("T-CREATE-2: megadrive with ayther_synthetic.md and 64 KiB zeros") {
  const auto rom = load_file(TESSERA_ORIGINAL_ROM);
  const std::vector<std::uint8_t> mem(65536, 0);
  const std::string_view id = "megadrive";
  const auto cfg = build_config(id, mem);

  auto info = initialized<tessera_session_create_info_v1>();
  info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                     id.size()};
  info.content = {rom.data(), rom.size()};
  info.config = {cfg.data(), cfg.size()};
  info.initial_persistent_memory = {mem.data(), mem.size()};
  info.system_override = TESSERA_SYSTEM_MEGA_DRIVE;
  auto ctx = initialized<tessera_context_v1>();
  tessera_session session = 0;
  REQUIRE(tessera_session_create_v1(&info, &session, &ctx) == TESSERA_OK);
  verify_config_sha_in_state_and_checkpoint(session, cfg);
  REQUIRE(tessera_session_close_v1(session, &ctx) == TESSERA_OK);
}
#endif

#if TESSERA_CLOWN_REFERENCE
TEST_CASE("TK-123: clownmdemu with ayther_synthetic.md and 64 KiB zeros") {
  const auto rom = load_file(TESSERA_ORIGINAL_ROM);
  const std::vector<std::uint8_t> mem(65536, 0);
  const std::string_view id = "clownmdemu";
  const auto cfg = build_config(id, mem);

  auto info = initialized<tessera_session_create_info_v1>();
  info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                     id.size()};
  info.content = {rom.data(), rom.size()};
  info.config = {cfg.data(), cfg.size()};
  info.initial_persistent_memory = {mem.data(), mem.size()};
  info.system_override = TESSERA_SYSTEM_MEGA_DRIVE;
  auto ctx = initialized<tessera_context_v1>();
  tessera_session session = 0;
  REQUIRE(tessera_session_create_v1(&info, &session, &ctx) == TESSERA_OK);
  verify_config_sha_in_state_and_checkpoint(session, cfg);
  REQUIRE(tessera_session_close_v1(session, &ctx) == TESSERA_OK);
}
#endif

#if TESSERA_SMS
TEST_CASE("T-CREATE-3: mastersystem, gamegear and sg1000 create OK") {
  auto ctx = initialized<tessera_context_v1>();
  {
    const auto sms_rom = make_sms_rom(0x4C);
    const auto cfg = build_config("mastersystem", {});
    const std::string_view id = "mastersystem";
    auto info = initialized<tessera_session_create_info_v1>();
    info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                       id.size()};
    info.content = {sms_rom.data(), sms_rom.size()};
    info.config = {cfg.data(), cfg.size()};
    info.system_override = TESSERA_SYSTEM_MASTER_SYSTEM;
    tessera_session session = 0;
    REQUIRE(tessera_session_create_v1(&info, &session, &ctx) == TESSERA_OK);
    REQUIRE(tessera_session_close_v1(session, &ctx) == TESSERA_OK);
  }
  {
    const auto gg_rom = make_sms_rom(0x6C);
    const auto cfg = build_config("gamegear", {});
    const std::string_view id = "gamegear";
    auto info = initialized<tessera_session_create_info_v1>();
    info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                       id.size()};
    info.content = {gg_rom.data(), gg_rom.size()};
    info.config = {cfg.data(), cfg.size()};
    info.system_override = TESSERA_SYSTEM_GAME_GEAR;
    tessera_session session = 0;
    REQUIRE(tessera_session_create_v1(&info, &session, &ctx) == TESSERA_OK);
    REQUIRE(tessera_session_close_v1(session, &ctx) == TESSERA_OK);
  }
  {
    const std::vector<std::uint8_t> sg_rom(0x4000, 0x00);
    const auto cfg = build_config("sg1000", {});
    const std::string_view id = "sg1000";
    auto info = initialized<tessera_session_create_info_v1>();
    info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                       id.size()};
    info.content = {sg_rom.data(), sg_rom.size()};
    info.config = {cfg.data(), cfg.size()};
    info.system_override = TESSERA_SYSTEM_SG1000;
    tessera_session session = 0;
    REQUIRE(tessera_session_create_v1(&info, &session, &ctx) == TESSERA_OK);
    REQUIRE(tessera_session_close_v1(session, &ctx) == TESSERA_OK);
  }
}
#endif

TEST_CASE(
    "T-CREATE-4 & T-CREATE-5: foreign build_id and invalid backend memory") {
  const auto rom = fx01::content(2);
  const auto mem = fx01::memory();
  const std::string_view syn = "synthetic.complete";
  auto cfg = build_config(syn, mem);

  // T-CREATE-4: alter a byte in tag 3 (build_id)
  std::size_t pos = 0;
  std::size_t tag3_offset = 0;
  while (pos + 16 <= cfg.size()) {
    const auto tag = static_cast<std::uint32_t>(fx01::read(cfg, pos, 4));
    const auto len = static_cast<std::size_t>(fx01::read(cfg, pos + 8, 8));
    if (tag == 3) {
      tag3_offset = pos + 16;
      break;
    }
    pos += 16 + len;
  }
  REQUIRE(tag3_offset != 0);
  cfg[tag3_offset] ^= 0xFF;

  auto info = initialized<tessera_session_create_info_v1>();
  info.backend_id = {reinterpret_cast<const std::uint8_t *>(syn.data()),
                     syn.size()};
  info.content = {rom.data(), rom.size()};
  info.config = {cfg.data(), cfg.size()};
  info.initial_persistent_memory = {mem.data(), mem.size()};
  auto ctx = initialized<tessera_context_v1>();
  tessera_session session = 0;
  CHECK(tessera_session_create_v1(&info, &session, &ctx) ==
        TESSERA_INVALID_ARGUMENT);
  CHECK(ctx.phase == TESSERA_PHASE_CREATE);

  // T-CREATE-5: invalid memory for synthetic (15 bytes) -> helper OK, create
  // rejects it (INVALID_ARGUMENT in synthetic backend)
  const std::vector<std::uint8_t> short_mem(15, 0);
  const auto short_cfg = build_config(syn, short_mem);
  info.config = {short_cfg.data(), short_cfg.size()};
  info.initial_persistent_memory = {short_mem.data(), short_mem.size()};
  CHECK(tessera_session_create_v1(&info, &session, &ctx) ==
        TESSERA_INVALID_ARGUMENT);

#if TESSERA_MEGADRIVE
  const auto md_rom = load_file(TESSERA_ORIGINAL_ROM);
  const std::string_view md_id = "megadrive";
  for (const auto &bad_mem : {std::vector<std::uint8_t>(16, 0),
                              std::vector<std::uint8_t>(65536, 1)}) {
    const auto md_cfg = build_config(md_id, bad_mem);
    auto md_info = initialized<tessera_session_create_info_v1>();
    md_info.backend_id = {reinterpret_cast<const std::uint8_t *>(md_id.data()),
                          md_id.size()};
    md_info.content = {md_rom.data(), md_rom.size()};
    md_info.config = {md_cfg.data(), md_cfg.size()};
    md_info.initial_persistent_memory = {bad_mem.data(), bad_mem.size()};
    md_info.system_override = TESSERA_SYSTEM_MEGA_DRIVE;
    CHECK(tessera_session_create_v1(&md_info, &session, &ctx) ==
          TESSERA_UNSUPPORTED_CAPABILITY);
  }
#endif
}
