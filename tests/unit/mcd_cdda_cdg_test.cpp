#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

#include "mcd/cd_drive.hpp"
#include "mcd/disc_image.hpp"
#include "mcd/gate_array.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <vector>

TEST_CASE("CdDrive plays CD-DA audio track and applies fader attenuation") {
  const auto dir =
      std::filesystem::temp_directory_path() / "tessera_mcd_cdda_test";
  std::filesystem::create_directories(dir);

  // Track 1: 2 sectors Data, Track 2: 4 sectors Audio with S16LE 0x2000/-0x2000
  // wave
  std::vector<std::uint8_t> track1(2048 * 2, 0);
  const std::string hdr = "SEGADISCSYSTEM  CDDA";
  std::copy(hdr.begin(), hdr.end(), track1.begin());
  {
    std::ofstream f(dir / "t1.iso", std::ios::binary);
    f.write(reinterpret_cast<const char *>(track1.data()),
            static_cast<std::streamsize>(track1.size()));
  }

  std::vector<std::uint8_t> track2(2352 * 4, 0);
  for (std::size_t i = 0; i < track2.size(); i += 4) {
    // Left = +4096 (0x1000), Right = -4096 (0xF000)
    track2[i + 0] = 0x00;
    track2[i + 1] = 0x10;
    track2[i + 2] = 0x00;
    track2[i + 3] = 0xF0;
  }
  {
    std::ofstream f(dir / "t2.bin", std::ios::binary);
    f.write(reinterpret_cast<const char *>(track2.data()),
            static_cast<std::streamsize>(track2.size()));
  }

  const auto cue_path = dir / "cdda.cue";
  {
    std::ofstream f(cue_path);
    f << "FILE \"t1.iso\" BINARY\n"
      << "  TRACK 01 MODE1/2048\n"
      << "    INDEX 01 00:00:00\n"
      << "FILE \"t2.bin\" BINARY\n"
      << "  TRACK 02 AUDIO\n"
      << "    INDEX 01 00:00:00\n";
  }

  tessera::mcd::DiscImage disc;
  REQUIRE(disc.load_from_file(cue_path).ok);

  tessera::mcd::GateArray ga;
  tessera::mcd::CdDrive drive;
  drive.attach_disc(&disc);

  // Issue CDD Play command at 00:02:02 (LBA 2 = start of Track 2 Audio).
  drive.write_reg(0x42, 0x0300, ga); // cmd=3 (Play)
  drive.write_reg(0x44, 0x0000, ga); // M = 00
  drive.write_reg(0x46, 0x0002, ga); // S = 02
  drive.write_reg(0x48, 0x0002, ga); // F = 02
  drive.write_reg(0x4A, 0x0000, ga); // execute

  CHECK(drive.status() == tessera::mcd::CdDrive::DriveStatus::Playing);
  CHECK(drive.current_lba() == 2);

  std::vector<std::int16_t> audio(800 * 2, 0);
  drive.step_frame(ga, audio, 48000, false);
  const bool has_cdda = std::any_of(audio.begin(), audio.end(),
                                    [](std::int16_t s) { return s != 0; });
  CHECK(has_cdda);

  // Fader = 0 silences CD-DA output.
  drive.write_reg(0x34, 0x0000, ga);
  std::vector<std::int16_t> muted(800 * 2, 0);
  drive.step_frame(ga, muted, 48000, false);
  CHECK(std::all_of(muted.begin(), muted.end(),
                    [](std::int16_t s) { return s == 0; }));

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST_CASE("CdgDecoder decodes color table, memory preset and tile block") {
  tessera::mcd::CdgDecoder cdg;
  cdg.reset();

  // Packet 1: Load Color Table Low (instr=30) -> color 1 = bright red
  // (R=15,G=0,B=0)
  std::array<std::uint8_t, 24> pkt_pal{};
  pkt_pal[0] = 0x09;
  pkt_pal[1] = 30;
  // Color 1 is at data[2..3] (pkt[6..7]): hi = R3..0 << 2 = 0x3C, lo = 0x00
  pkt_pal[6] = 0x3C;
  pkt_pal[7] = 0x00;
  cdg.feed_packet(pkt_pal);

  // Packet 2: Memory Preset (instr=1) -> color 0, repeat 0
  std::array<std::uint8_t, 24> pkt_clear{};
  pkt_clear[0] = 0x09;
  pkt_clear[1] = 1;
  cdg.feed_packet(pkt_clear);

  // Packet 3: Tile Block Normal (instr=6) at row=0, col=0, col0=0, col1=1, top
  // row all 1s
  std::array<std::uint8_t, 24> pkt_tile{};
  pkt_tile[0] = 0x09;
  pkt_tile[1] = 6;
  pkt_tile[4] = 0x00; // col0
  pkt_tile[5] = 0x01; // col1
  pkt_tile[6] = 0x00; // row=0
  pkt_tile[7] = 0x00; // col=0
  pkt_tile[8] = 0x3F; // 6 pixels set in row 0
  cdg.feed_packet(pkt_tile);

  CHECK(cdg.pixel(0, 0) == 1);
  CHECK(cdg.pixel(5, 0) == 1);
  CHECK(cdg.pixel(0, 1) == 0);

  std::vector<std::uint8_t> rgba(tessera::mcd::CdgDecoder::kWidth *
                                     tessera::mcd::CdgDecoder::kHeight * 4,
                                 0);
  cdg.render_rgba(rgba);
  // Pixel (0,0) is red: R=255, G=0, B=0, A=255
  CHECK(rgba[0] == 255);
  CHECK(rgba[1] == 0);
  CHECK(rgba[2] == 0);
  CHECK(rgba[3] == 255);
}
