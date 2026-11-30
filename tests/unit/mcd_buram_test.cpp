#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "mcd/buram.hpp"
#include "mcd/gate_array.hpp"

#include <filesystem>
#include <fstream>
#include <vector>

TEST_CASE(
    "BuRam internal 8 KiB is wired to GateArray $FE0000-$FE3FFF odd bytes") {
  tessera::mcd::GateArray ga;
  tessera::mcd::BuRam buram;

  ga.set_buram_hooks(
      [&](std::uint32_t off) { return buram.read_internal(off); },
      [&](std::uint32_t off, std::uint8_t v) { buram.write_internal(off, v); });

  ga.sub_write8(0xFE0001U, 0x42U);
  ga.sub_write8(0xFE0003U, 0x99U);
  CHECK(ga.sub_read8(0xFE0001U) == 0x42U);
  CHECK(ga.sub_read8(0xFE0003U) == 0x99U);
  CHECK(buram.internal_bytes()[0] == 0x42U);
  CHECK(buram.internal_bytes()[1] == 0x99U);
  CHECK(buram.dirty());
}

TEST_CASE("BuRam saves atomically and exchanges byte-compatible .brm images") {
  const auto dir =
      std::filesystem::temp_directory_path() / "tessera_mcd_buram_test";
  std::filesystem::create_directories(dir);
  const auto brm_path = dir / "scd.brm";

  // Simulate an 8 KiB .brm file created by gpgx.
  std::vector<std::uint8_t> external_brm(tessera::mcd::BuRam::kInternalSize,
                                         0xAA);
  external_brm[0] = 'S';
  external_brm[1] = 'A';
  external_brm[2] = 'V';
  external_brm[3] = 'E';
  {
    std::ofstream f(brm_path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(external_brm.data()),
            static_cast<std::streamsize>(external_brm.size()));
  }

  tessera::mcd::BuRam buram;
  REQUIRE(buram.load_atomic(brm_path));
  CHECK(buram.read_internal(0x0001U) == 'S');
  CHECK(buram.read_internal(0x0003U) == 'A');
  CHECK(buram.read_internal(0x0005U) == 'V');
  CHECK(buram.read_internal(0x0007U) == 'E');

  // Update byte 4 via BuRam and save atomically back to scd.brm.
  buram.write_internal(0x0009U, 0x55U);
  REQUIRE(buram.save_atomic(brm_path));
  auto tmp_path = brm_path;
  tmp_path += ".tmp";
  CHECK_FALSE(std::filesystem::exists(tmp_path));

  // Verify exact byte-for-byte persistence.
  tessera::mcd::BuRam reloaded;
  REQUIRE(reloaded.load_atomic(brm_path));
  CHECK(reloaded.internal_bytes().size() == tessera::mcd::BuRam::kInternalSize);
  CHECK(reloaded.internal_bytes()[4] == 0x55U);
  CHECK(reloaded.internal_bytes()[0] == 'S');

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST_CASE("BuRam cart enforces write-protect register at $7FFFFF") {
  tessera::mcd::BuRam buram(tessera::mcd::BuRam::kDefaultCartSize);
  CHECK(buram.has_cart());
  CHECK(buram.cart_write_protect());

  buram.write_cart(0x600001U, 0x12U);
  CHECK(buram.read_cart(0x600001U) == 0x00U);

  buram.write_cart(0x7FFFFFU, 0x01U); // Unlock writes
  CHECK_FALSE(buram.cart_write_protect());
  buram.write_cart(0x600001U, 0x12U);
  CHECK(buram.read_cart(0x600001U) == 0x12U);
}
