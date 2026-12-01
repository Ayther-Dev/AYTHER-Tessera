#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "api/call.hpp"
#include "build_identity.hpp"
#include "domain/wire.hpp"
#include "systems/system_registry.hpp"
#include <doctest/doctest.h>
#include <tessera/tessera.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace {

template <class T> T initialized() {
  T value{};
  value.header = {sizeof(T), TESSERA_ABI_MAJOR, 0};
  return value;
}

std::array<std::uint8_t, 32> current_build_id() {
  const std::string_view text = TESSERA_CORE_BUILD_ID;
  std::array<std::uint8_t, 32> result{};
  auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (std::size_t i = 0; i < 32; ++i)
    result[i] = static_cast<std::uint8_t>(value(text[i * 2]) * 16 +
                                          value(text[i * 2 + 1]));
  return result;
}

std::vector<std::uint8_t> fx01_memory() {
  std::vector<std::uint8_t> mem(16);
  for (std::size_t j = 0; j < mem.size(); ++j)
    mem[j] = static_cast<std::uint8_t>((3 + 17 * j) % 256);
  return mem;
}

std::vector<std::uint8_t> default_memory_for(std::string_view id) {
  if (id == "megadrive" || id == "clownmdemu" || id == "pico")
    return std::vector<std::uint8_t>(65536, 0);
  if (id == "synthetic.minimal" || id == "synthetic.complete")
    return fx01_memory();
  return {};
}

std::size_t expected_size_for(std::string_view id) {
  if (id == "megadrive")
    return 2797;
  if (id == "megacd")
    return 2794;
  if (id == "pico")
    return 2792;
  if (id == "mastersystem")
    return 2800;
  if (id == "gamegear")
    return 2796;
  if (id == "sg1000")
    return 2794;
  if (id == "synthetic.minimal")
    return 1077;
  if (id == "synthetic.complete")
    return 1078;
  if (id == "clownmdemu")
    return 1267;
  return 0;
}

tessera_session_config_info_v1 make_info(std::string_view id,
                                         const std::vector<std::uint8_t> &mem) {
  auto info = initialized<tessera_session_config_info_v1>();
  info.backend_id = {reinterpret_cast<const std::uint8_t *>(id.data()),
                     id.size()};
  info.initial_persistent_memory = {mem.empty() ? nullptr : mem.data(),
                                    mem.size()};
  return info;
}

} // namespace

TEST_CASE("TK-112: SystemRegistry::find matches exact id only") {
  using tessera::SystemRegistry;
  CHECK(SystemRegistry::find("megadrive") != nullptr);
  CHECK(SystemRegistry::find("synthetic.complete") != nullptr);
  CHECK(SystemRegistry::find("MegaDrive") == nullptr);
  CHECK(SystemRegistry::find("") == nullptr);
  const std::string with_nul("megadrive\0", 10);
  CHECK(SystemRegistry::find(with_nul) == nullptr);
}

TEST_CASE("T-ERR: context, struct, alignment, overlaps and priority") {
  const std::string_view id = "synthetic.complete";
  const auto mem = fx01_memory();
  auto info = make_info(id, mem);
  std::array<std::uint8_t, 2048> out_buf{};
  out_buf.fill(0xA5);
  std::uint64_t required = UINT64_C(0xDEADBEEFCAFEBABE);
  auto ctx = initialized<tessera_context_v1>();

  SUBCASE("invalid context") {
    CHECK(tessera_session_config_build_v1(
              &info, {out_buf.data(), out_buf.size()}, &required, nullptr) ==
          TESSERA_INVALID_ARGUMENT);
    alignas(8) std::array<std::uint8_t, 128> raw_ctx{};
    auto *misaligned_ctx =
        reinterpret_cast<tessera_context_v1 *>(raw_ctx.data() + 1);
    CHECK(tessera_session_config_build_v1(
              &info, {out_buf.data(), out_buf.size()}, &required,
              misaligned_ctx) == TESSERA_INVALID_ARGUMENT);
    auto bad_ctx = initialized<tessera_context_v1>();
    bad_ctx.header.size = 63;
    CHECK(tessera_session_config_build_v1(
              &info, {out_buf.data(), out_buf.size()}, &required, &bad_ctx) ==
          TESSERA_ABI_INCOMPATIBLE);
    bad_ctx = initialized<tessera_context_v1>();
    bad_ctx.header.minor = 2;
    CHECK(tessera_session_config_build_v1(
              &info, {out_buf.data(), out_buf.size()}, &required, &bad_ctx) ==
          TESSERA_ABI_INCOMPATIBLE);
    CHECK(required == UINT64_C(0xDEADBEEFCAFEBABE));
  }

  SUBCASE("null or misaligned in / required") {
    CHECK(tessera_session_config_build_v1(
              nullptr, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(ctx.phase == TESSERA_PHASE_VALIDATE);
    CHECK(tessera_session_config_build_v1(
              &info, {out_buf.data(), out_buf.size()}, nullptr, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(ctx.phase == TESSERA_PHASE_VALIDATE);

    alignas(8) std::array<std::uint8_t, 128> raw{};
    auto *bad_in = reinterpret_cast<const tessera_session_config_info_v1 *>(
        raw.data() + 1);
    CHECK(tessera_session_config_build_v1(
              bad_in, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    auto *bad_req = reinterpret_cast<std::uint64_t *>(raw.data() + 1);
    CHECK(tessera_session_config_build_v1(
              &info, {out_buf.data(), out_buf.size()}, bad_req, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(required == UINT64_C(0xDEADBEEFCAFEBABE));
  }

  SUBCASE("header size, major, minor, flags, reserved") {
    auto bad = info;
    bad.header.size = 47;
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_ABI_INCOMPATIBLE);
    CHECK(ctx.phase == TESSERA_PHASE_VALIDATE);

    bad = info;
    bad.header.major = 2;
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_ABI_INCOMPATIBLE);

    bad = info;
    bad.header.minor = 2;
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_ABI_INCOMPATIBLE);

    bad = info;
    bad.flags = 1;
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(ctx.phase == TESSERA_PHASE_VALIDATE);

    bad = info;
    bad.reserved = 1;
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(required == UINT64_C(0xDEADBEEFCAFEBABE));

    // size 49 (>= 48) is accepted
    struct ExtendedInfo {
      tessera_session_config_info_v1 base;
      std::uint8_t extra[8]{};
    } ext{info, {}};
    ext.base.header.size = 49;
    std::uint64_t ext_req = 0;
    CHECK(tessera_session_config_build_v1(&ext.base,
                                          {out_buf.data(), out_buf.size()},
                                          &ext_req, &ctx) == TESSERA_OK);
    CHECK(ext_req == 1078);
  }

  SUBCASE("overlaps") {
    CHECK(tessera_session_config_build_v1(
              &info, {reinterpret_cast<std::uint8_t *>(&info), sizeof(info)},
              &required, &ctx) == TESSERA_INVALID_ARGUMENT);
    CHECK(tessera_session_config_build_v1(
              &info,
              {reinterpret_cast<std::uint8_t *>(&required), sizeof(required)},
              &required, &ctx) == TESSERA_INVALID_ARGUMENT);
    CHECK(tessera_session_config_build_v1(
              &info, {reinterpret_cast<std::uint8_t *>(&ctx), sizeof(ctx)},
              &required, &ctx) == TESSERA_INVALID_ARGUMENT);
    CHECK(required == UINT64_C(0xDEADBEEFCAFEBABE));
  }

  SUBCASE("backend_id and memory errors and priority") {
    // empty id
    auto bad = make_info("", mem);
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(ctx.phase == TESSERA_PHASE_VALIDATE);

    // 64-byte id
    const std::string long_id(64, 'a');
    bad = make_info(long_id, mem);
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);

    // embedded NUL
    const std::string nul_id("megadrive\0", 10);
    bad = make_info(nul_id, mem);
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);

    // wrong case
    bad = make_info("MegaDrive", mem);
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_IMPLEMENTATION_UNAVAILABLE);
    CHECK(ctx.phase == TESSERA_PHASE_VALIDATE);

    // unknown id with small buffer -> IMPLEMENTATION_UNAVAILABLE before
    // TOO_SMALL
    bad = make_info("nonexistent", mem);
    CHECK(
        tessera_session_config_build_v1(&bad, {nullptr, 0}, &required, &ctx) ==
        TESSERA_IMPLEMENTATION_UNAVAILABLE);
    CHECK(required == UINT64_C(0xDEADBEEFCAFEBABE));

#if !TESSERA_CLOWN_REFERENCE
    bad = make_info("clownmdemu", mem);
    CHECK(
        tessera_session_config_build_v1(&bad, {nullptr, 0}, &required, &ctx) ==
        TESSERA_IMPLEMENTATION_UNAVAILABLE);
#endif

    // null data with bytes > 0
    bad = info;
    bad.backend_id = {nullptr, 5};
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    bad = info;
    bad.initial_persistent_memory = {nullptr, 16};
    CHECK(tessera_session_config_build_v1(
              &bad, {out_buf.data(), out_buf.size()}, &required, &ctx) ==
          TESSERA_INVALID_ARGUMENT);
    CHECK(required == UINT64_C(0xDEADBEEFCAFEBABE));
  }
}

TEST_CASE("T-BUF: buffer protocol and sentinel preservation") {
  const auto mem = fx01_memory();
  const auto info = make_info("synthetic.complete", mem);
  auto ctx = initialized<tessera_context_v1>();
  std::uint64_t required = 0;

  REQUIRE(tessera_session_config_build_v1(&info, {nullptr, 0}, &required,
                                          &ctx) == TESSERA_BUFFER_TOO_SMALL);
  REQUIRE(required == 1078);

  std::vector<std::uint8_t> buf(required + 8, 0xA5);
  CHECK(tessera_session_config_build_v1(&info, {buf.data(), required - 1},
                                        &required,
                                        &ctx) == TESSERA_BUFFER_TOO_SMALL);
  CHECK(std::all_of(buf.begin(), buf.end(), [](auto b) { return b == 0xA5; }));

  std::vector<std::uint8_t> exact(required, 0);
  CHECK(tessera_session_config_build_v1(&info, {exact.data(), exact.size()},
                                        &required, &ctx) == TESSERA_OK);

  CHECK(tessera_session_config_build_v1(&info, {buf.data(), buf.size()},
                                        &required, &ctx) == TESSERA_OK);
  CHECK(std::equal(exact.begin(), exact.end(), buf.begin()));
  CHECK(std::all_of(buf.begin() + static_cast<std::ptrdiff_t>(required),
                    buf.end(), [](auto b) { return b == 0xA5; }));
}

TEST_CASE("T-EQ & T-LIM: equivalence with wire::configuration and limits") {
  auto ctx = initialized<tessera_context_v1>();
  std::uint32_t count = 0;
  REQUIRE(tessera_backends_enumerate_v1(nullptr, 0, &count, &ctx) ==
          TESSERA_BUFFER_TOO_SMALL);
  std::vector<tessera_backend_info_v1> backends(count);
  for (auto &b : backends)
    b = initialized<tessera_backend_info_v1>();
  REQUIRE(tessera_backends_enumerate_v1(backends.data(), count, &count, &ctx) ==
          TESSERA_OK);

  const auto build_id = current_build_id();
  for (const auto &b : backends) {
    const std::string id(b.id);
    CAPTURE(id);
    const auto mem = default_memory_for(id);
    const auto info = make_info(id, mem);
    std::uint64_t required = 0;
    REQUIRE(tessera_session_config_build_v1(&info, {nullptr, 0}, &required,
                                            &ctx) == TESSERA_BUFFER_TOO_SMALL);
    CHECK(required <= 4096);
    CHECK(required == expected_size_for(id));
    std::vector<std::uint8_t> actual(required);
    REQUIRE(tessera_session_config_build_v1(&info,
                                            {actual.data(), actual.size()},
                                            &required, &ctx) == TESSERA_OK);
    const auto expected = tessera::wire::configuration(
        id, build_id,
        tessera::wire::View{mem.empty() ? nullptr : mem.data(), mem.size()});
    CHECK(actual == expected);
  }

  // T-LIM-1: 64 MiB memory OK, 64 MiB + 1 INVALID_ARGUMENT
  const std::vector<std::uint8_t> max_mem(tessera::api::byte_limit, 0);
  auto lim_info = make_info("synthetic.minimal", max_mem);
  std::uint64_t req = 0;
  std::vector<std::uint8_t> out(2048);
  CHECK(tessera_session_config_build_v1(&lim_info, {out.data(), out.size()},
                                        &req, &ctx) == TESSERA_OK);
  lim_info.initial_persistent_memory.bytes = tessera::api::byte_limit + 1;
  CHECK(tessera_session_config_build_v1(&lim_info, {out.data(), out.size()},
                                        &req,
                                        &ctx) == TESSERA_INVALID_ARGUMENT);

  // T-LIM-2: 63-byte id reaches lookup, 64-byte id is INVALID_ARGUMENT
  const std::string id63(63, 'x');
  auto id_info = make_info(id63, {});
  CHECK(tessera_session_config_build_v1(&id_info, {nullptr, 0}, &req, &ctx) ==
        TESSERA_IMPLEMENTATION_UNAVAILABLE);
  const std::string id64(64, 'x');
  id_info = make_info(id64, {});
  CHECK(tessera_session_config_build_v1(&id_info, {nullptr, 0}, &req, &ctx) ==
        TESSERA_INVALID_ARGUMENT);
}

TEST_CASE("T-DET-1: deterministic across repeated calls and locale changes") {
  const auto mem = fx01_memory();
  const auto info = make_info("synthetic.complete", mem);
  auto ctx = initialized<tessera_context_v1>();
  std::vector<std::uint8_t> first(1078);
  std::uint64_t req = 0;
  REQUIRE(tessera_session_config_build_v1(&info, {first.data(), first.size()},
                                          &req, &ctx) == TESSERA_OK);
  const char *prev = std::setlocale(LC_ALL, nullptr);
  const std::string saved = prev ? prev : "C";
  (void)std::setlocale(LC_ALL, "C");
  std::vector<std::uint8_t> second(1078);
  REQUIRE(tessera_session_config_build_v1(&info, {second.data(), second.size()},
                                          &req, &ctx) == TESSERA_OK);
  CHECK(first == second);
  (void)std::setlocale(LC_ALL, saved.c_str());
}
