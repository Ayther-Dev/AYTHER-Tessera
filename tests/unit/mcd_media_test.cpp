#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "mcd/bios.hpp"
#include "mcd/disc_image.hpp"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> make_valid_bios(char region_char) {
  std::vector<std::uint8_t> bios(tessera::mcd::kBiosSizeBytes, 0xFF);
  // 68000 vectors: SP = $00FFFE00, PC = $00000200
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
  bios[0x1F0] = static_cast<std::uint8_t>(region_char);
  return bios;
}

void write_be16(std::vector<std::uint8_t> &buf, std::size_t off,
                std::uint16_t v) {
  buf[off] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
  buf[off + 1] = static_cast<std::uint8_t>(v & 0xFF);
}

void write_be32(std::vector<std::uint8_t> &buf, std::size_t off,
                std::uint32_t v) {
  buf[off] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
  buf[off + 1] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
  buf[off + 2] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
  buf[off + 3] = static_cast<std::uint8_t>(v & 0xFF);
}

void write_be64(std::vector<std::uint8_t> &buf, std::size_t off,
                std::uint64_t v) {
  write_be32(buf, off, static_cast<std::uint32_t>(v >> 32));
  write_be32(buf, off + 4, static_cast<std::uint32_t>(v & 0xFFFFFFFFU));
}

// Wraps raw bytes into a valid uncompressed (BTYPE=0) zlib stream.
std::vector<std::uint8_t> make_zlib_stored(std::span<const std::uint8_t> src) {
  std::vector<std::uint8_t> out;
  out.push_back(0x78); // CMF: deflate, 32K window
  out.push_back(0x01); // FLG: FCHECK valid (0x7801 % 31 == 0)
  std::size_t pos = 0;
  while (pos < src.size() || pos == 0) {
    const std::size_t chunk = std::min<std::size_t>(src.size() - pos, 65535);
    const bool final_block = (pos + chunk >= src.size());
    out.push_back(final_block ? 0x01 : 0x00);
    const auto len = static_cast<std::uint16_t>(chunk);
    const auto nlen = static_cast<std::uint16_t>(~len);
    out.push_back(static_cast<std::uint8_t>(len & 0xFF));
    out.push_back(static_cast<std::uint8_t>(len >> 8));
    out.push_back(static_cast<std::uint8_t>(nlen & 0xFF));
    out.push_back(static_cast<std::uint8_t>(nlen >> 8));
    out.insert(out.end(), src.begin() + static_cast<std::ptrdiff_t>(pos),
               src.begin() + static_cast<std::ptrdiff_t>(pos + chunk));
    pos += chunk;
    if (src.empty()) {
      break;
    }
  }
  return out;
}

std::vector<std::uint8_t> make_chd_v5_zlib(std::span<const std::uint8_t> sector0,
                                           bool compressed) {
  constexpr std::uint32_t kUnitBytes = 2448;
  constexpr std::uint32_t kHunkBytes = 2448;
  constexpr std::uint32_t kHeaderLen = 124;
  constexpr std::uint32_t kMapLen = 12;

  std::vector<std::uint8_t> hunk_raw(kHunkBytes, 0);
  // Sync + Mode1 header + 2048 user bytes
  hunk_raw[0] = 0x00;
  for (int i = 1; i <= 10; ++i)
    hunk_raw[static_cast<std::size_t>(i)] = 0xFF;
  hunk_raw[11] = 0x00;
  hunk_raw[15] = 0x01;
  std::copy_n(sector0.begin(), std::min<std::size_t>(sector0.size(), 2048),
              hunk_raw.begin() + 16);

  const std::vector<std::uint8_t> payload =
      compressed ? make_zlib_stored(hunk_raw) : hunk_raw;

  const std::string meta_str = "TRACK:1 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:1";
  const std::size_t meta_offset = kHeaderLen + (compressed ? 12 : 4);
  const std::size_t data_offset = meta_offset + 16 + meta_str.size();

  std::vector<std::uint8_t> chd(data_offset + payload.size(), 0);
  const std::string magic = "MComprHD";
  std::copy(magic.begin(), magic.end(), chd.begin());
  write_be32(chd, 8, kHeaderLen);
  write_be32(chd, 12, 5); // version 5
  if (compressed) {
    // 'zlib'
    chd[16] = 'z';
    chd[17] = 'l';
    chd[18] = 'i';
    chd[19] = 'b';
  }
  write_be64(chd, 32, kHunkBytes);  // logicalbytes
  write_be64(chd, 40, kHeaderLen);  // mapoffset
  write_be64(chd, 48, meta_offset); // metaoffset
  write_be32(chd, 56, kHunkBytes);  // hunkbytes
  write_be32(chd, 60, kUnitBytes);  // unitbytes

  if (compressed) {
    chd[kHeaderLen] = 0; // codec 0 (zlib)
    chd[kHeaderLen + 1] = static_cast<std::uint8_t>((payload.size() >> 16) & 0xFF);
    chd[kHeaderLen + 2] = static_cast<std::uint8_t>((payload.size() >> 8) & 0xFF);
    chd[kHeaderLen + 3] = static_cast<std::uint8_t>(payload.size() & 0xFF);
    // 48-bit offset
    chd[kHeaderLen + 4] = 0;
    chd[kHeaderLen + 5] = 0;
    write_be32(chd, kHeaderLen + 6, static_cast<std::uint32_t>(data_offset));
  } else {
    write_be32(chd, kHeaderLen,
               static_cast<std::uint32_t>(data_offset / kHunkBytes));
    // For uncompressed map test we align data_offset if needed; skip raw test
    // or use compressed=true which handles exact byte offsets.
    (void)kMapLen;
  }

  // Metadata entry CHTR
  chd[meta_offset] = 'C';
  chd[meta_offset + 1] = 'H';
  chd[meta_offset + 2] = 'T';
  chd[meta_offset + 3] = 'R';
  write_be32(chd, meta_offset + 4,
             static_cast<std::uint32_t>(meta_str.size()));
  write_be64(chd, meta_offset + 8, 0);
  std::copy(meta_str.begin(), meta_str.end(), chd.begin() + meta_offset + 16);
  std::copy(payload.begin(), payload.end(), chd.begin() + data_offset);
  return chd;
}

} // namespace

TEST_CASE("Mega-CD BIOS validation detects missing, invalid and valid BIOS") {
  const auto empty_res = tessera::mcd::validate_bios({});
  CHECK_FALSE(empty_res.ok);
  CHECK(empty_res.error_code == "bios.missing");

  std::vector<std::uint8_t> wrong_size(1024, 0);
  const auto size_res = tessera::mcd::validate_bios(wrong_size);
  CHECK_FALSE(size_res.ok);
  CHECK(size_res.error_code == "bios.invalid");

  auto bad_sig = make_valid_bios('U');
  bad_sig[0x100] = 'X';
  const auto sig_res = tessera::mcd::validate_bios(bad_sig);
  CHECK_FALSE(sig_res.ok);
  CHECK(sig_res.error_code == "bios.invalid");

  auto jp = make_valid_bios('J');
  auto us = make_valid_bios('U');
  auto eu = make_valid_bios('E');
  CHECK(tessera::mcd::validate_bios(jp).ok);
  CHECK(tessera::mcd::validate_bios(jp).region ==
        tessera::mcd::BiosRegion::Japan);
  CHECK(tessera::mcd::validate_bios(us).region ==
        tessera::mcd::BiosRegion::Usa);
  CHECK(tessera::mcd::validate_bios(eu).region ==
        tessera::mcd::BiosRegion::Europe);

  std::vector<std::uint8_t> loaded;
  const auto missing_file = tessera::mcd::load_bios_file(
      std::filesystem::temp_directory_path() / "nonexistent_mcd_bios.bin",
      loaded);
  CHECK_FALSE(missing_file.ok);
  CHECK(missing_file.error_code == "bios.missing");
}

TEST_CASE("Mega-CD DiscImage loads ISO-2048 and BIN-2352") {
  std::vector<std::uint8_t> iso(2048 * 2, 0);
  const std::string header = "SEGADISCSYSTEM  SYNTHETIC";
  std::copy(header.begin(), header.end(), iso.begin());
  iso[2048 + 42] = 0xAB;

  tessera::mcd::DiscImage img;
  const auto res = img.load_from_bytes(iso, "test.iso");
  REQUIRE(res.ok);
  CHECK(img.format() == tessera::mcd::DiscContainerFormat::Iso2048);
  CHECK(img.total_sectors() == 2);
  CHECK(img.has_sega_cd_header());
  CHECK(tessera::mcd::looks_like_megacd_disc(iso));

  std::array<std::uint8_t, 2048> sec1{};
  REQUIRE(img.read_sector_2048(1, sec1));
  CHECK(sec1[42] == 0xAB);

  // BIN-2352
  std::vector<std::uint8_t> bin(2352, 0);
  bin[0] = 0x00;
  for (int i = 1; i <= 10; ++i)
    bin[static_cast<std::size_t>(i)] = 0xFF;
  bin[11] = 0x00;
  bin[15] = 0x01;
  std::copy(header.begin(), header.end(), bin.begin() + 16);
  const auto bin_res = img.load_from_bytes(bin, "test.bin");
  REQUIRE(bin_res.ok);
  CHECK(img.format() == tessera::mcd::DiscContainerFormat::Bin2352);
  CHECK(img.has_sega_cd_header());
}

TEST_CASE("Mega-CD DiscImage loads multi-track CUE+BIN from disk") {
  const auto dir = std::filesystem::temp_directory_path() / "tessera_mcd_cue_test";
  std::filesystem::create_directories(dir);

  // Track 1: 2 sectors of Mode1/2048, Track 2: 2 sectors of CD-DA Audio (2352)
  std::vector<std::uint8_t> track1(2048 * 2, 0);
  const std::string header = "SEGADISCSYSTEM  CUE";
  std::copy(header.begin(), header.end(), track1.begin());
  {
    std::ofstream f(dir / "track01.iso", std::ios::binary);
    f.write(reinterpret_cast<const char *>(track1.data()),
            static_cast<std::streamsize>(track1.size()));
  }

  std::vector<std::uint8_t> track2(2352 * 2, 0x11);
  {
    std::ofstream f(dir / "track02.bin", std::ios::binary);
    f.write(reinterpret_cast<const char *>(track2.data()),
            static_cast<std::streamsize>(track2.size()));
  }

  const auto cue_path = dir / "disc.cue";
  {
    std::ofstream f(cue_path);
    f << "FILE \"track01.iso\" BINARY\n"
      << "  TRACK 01 MODE1/2048\n"
      << "    INDEX 01 00:00:00\n"
      << "FILE \"track02.bin\" BINARY\n"
      << "  TRACK 02 AUDIO\n"
      << "    INDEX 01 00:00:00\n";
  }

  tessera::mcd::DiscImage img;
  const auto res = img.load_from_file(cue_path);
  REQUIRE(res.ok);
  CHECK(img.format() == tessera::mcd::DiscContainerFormat::Cue);
  REQUIRE(img.tracks().size() == 2);
  CHECK(img.total_sectors() == 4);
  CHECK(img.tracks()[0].mode == tessera::mcd::TrackMode::Mode1_2048);
  CHECK(img.tracks()[1].mode == tessera::mcd::TrackMode::Audio);
  CHECK(img.tracks()[1].start_lba == 2);
  CHECK(img.has_sega_cd_header());

  std::array<std::uint8_t, 2352> audio_sec{};
  REQUIRE(img.read_sector_2352(2, audio_sec));
  CHECK(audio_sec[0] == 0x11);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST_CASE("Mega-CD DiscImage loads CHD v5 zlib and rejects truncated CHD") {
  std::vector<std::uint8_t> sec0(2048, 0);
  const std::string header = "SEGADISCSYSTEM  CHD";
  std::copy(header.begin(), header.end(), sec0.begin());
  sec0[512] = 0x5A;

  const auto chd = make_chd_v5_zlib(sec0, true);
  tessera::mcd::DiscImage img;
  const auto res = img.load_from_bytes(chd, "test.chd");
  REQUIRE(res.ok);
  CHECK(img.format() == tessera::mcd::DiscContainerFormat::Chd);
  CHECK(img.total_sectors() == 1);
  CHECK(img.has_sega_cd_header());

  std::array<std::uint8_t, 2048> out{};
  REQUIRE(img.read_sector_2048(0, out));
  CHECK(out[512] == 0x5A);

  std::vector<std::uint8_t> truncated(chd.begin(), chd.begin() + 64);
  const auto bad = img.load_from_bytes(truncated, "bad.chd");
  CHECK_FALSE(bad.ok);
}
