#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <tessera/tessera.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

template <class T> T initialized() {
  T value{};
  value.header = {sizeof(T), TESSERA_ABI_MAJOR, 0};
  return value;
}

std::vector<std::uint8_t> make_sms_rom() {
  std::vector<std::uint8_t> rom(0x8000, 0x00);
  const char tmr[] = "TMR SEGA";
  for (std::size_t i = 0; i < 8; ++i)
    rom[0x7FF0 + i] = static_cast<std::uint8_t>(tmr[i]);
  rom[0x7FFF] = 0x4C; // SMS Export region 4
  return rom;
}

} // namespace

TEST_CASE(
    "T-OFF-1: SMS OFF enumerates megadrive and the two synthetics in order") {
  auto context = initialized<tessera_context_v1>();
  std::uint32_t required = 0;
  REQUIRE(tessera_backends_enumerate_v1(nullptr, 0, &required, &context) ==
          TESSERA_BUFFER_TOO_SMALL);
  REQUIRE(required == 5);

  std::array<tessera_backend_info_v1, 5> backends{};
  for (auto &backend : backends)
    backend = initialized<tessera_backend_info_v1>();
  REQUIRE(tessera_backends_enumerate_v1(backends.data(), 5, &required,
                                        &context) == TESSERA_OK);
  CHECK(std::string(backends[0].id) == "megadrive");
  CHECK(std::string(backends[1].id) == "megacd");
  CHECK(std::string(backends[2].id) == "pico");
  CHECK(std::string(backends[3].id) == "synthetic.minimal");
  CHECK(std::string(backends[4].id) == "synthetic.complete");
}

TEST_CASE("T-OFF-3: TMR SEGA ROM detects MASTER_SYSTEM and auto-create returns "
          "IMPLEMENTATION_UNAVAILABLE") {
  const auto rom = make_sms_rom();
  auto context = initialized<tessera_context_v1>();
  auto detection = initialized<tessera_detection_v1>();
  std::array<tessera_candidate_v1, 4> candidates{};
  std::uint32_t required = 0;

  REQUIRE(tessera_detect_v1({rom.data(), rom.size()}, TESSERA_SYSTEM_NONE,
                            &detection, candidates.data(), 4, &required,
                            &context) == TESSERA_OK);
  CHECK(detection.outcome == 1);
  CHECK(detection.system == TESSERA_SYSTEM_MASTER_SYSTEM);

  auto info = initialized<tessera_session_create_info_v1>();
  info.backend_id = {nullptr, 0};
  info.content = {rom.data(), rom.size()};
  tessera_session session = 0;
  CHECK(tessera_session_create_v1(&info, &session, &context) ==
        TESSERA_IMPLEMENTATION_UNAVAILABLE);
  CHECK(session == 0);
}

TEST_CASE(
    "T-OFF-2: helper with mastersystem returns IMPLEMENTATION_UNAVAILABLE") {
  const std::string id = "mastersystem";
  auto info = initialized<tessera_session_config_info_v1>();
  info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                     id.size()};
  auto context = initialized<tessera_context_v1>();
  std::uint64_t required = 0;
  CHECK(tessera_session_config_build_v1(&info, {nullptr, 0}, &required,
                                        &context) ==
        TESSERA_IMPLEMENTATION_UNAVAILABLE);
  CHECK(context.phase == TESSERA_PHASE_VALIDATE);
  CHECK(required == 0);
}
