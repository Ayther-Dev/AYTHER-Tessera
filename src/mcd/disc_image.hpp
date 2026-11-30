#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::mcd {

enum class DiscContainerFormat : std::uint8_t {
  Unknown = 0,
  Iso2048 = 1,
  Bin2352 = 2,
  Cue = 3,
  Chd = 4,
};

enum class TrackMode : std::uint8_t {
  Mode1_2048 = 0,
  Mode1_2352 = 1,
  Mode2_2352 = 2,
  Audio = 3,
};

struct DiscTrack {
  std::uint8_t track_number{1};
  TrackMode mode{TrackMode::Mode1_2048};
  std::uint32_t start_lba{0};
  std::uint32_t sector_count{0};
  std::uint32_t pregap_frames{0};
  std::uint32_t sector_size{2048};
  std::uint32_t subchannel_size{0};
  std::uint64_t byte_offset{0};
  std::size_t file_index{0};
};

struct DiscLoadResult {
  bool ok{false};
  std::string error_code;
  std::string message;
};

class DiscImage {
public:
  DiscImage() = default;

  /// Loads a disc image from an in-memory buffer (ISO, BIN-2352, CHD v4/v5,
  /// or single-file CUE).
  [[nodiscard]] DiscLoadResult
  load_from_bytes(std::span<const std::uint8_t> bytes,
                  std::string_view hint_name = {});

  /// Loads a disc image from a file on disk (CUE with referenced BIN/ISO
  /// files, standalone ISO, BIN-2352, or CHD v4/v5).
  [[nodiscard]] DiscLoadResult
  load_from_file(const std::filesystem::path &path);

  void clear() noexcept;

  [[nodiscard]] bool is_loaded() const noexcept { return !tracks_.empty(); }
  [[nodiscard]] DiscContainerFormat format() const noexcept { return format_; }
  [[nodiscard]] std::uint32_t total_sectors() const noexcept {
    return total_sectors_;
  }
  [[nodiscard]] const std::vector<DiscTrack> &tracks() const noexcept {
    return tracks_;
  }

  /// Finds the track containing `lba`, or nullptr if out of range.
  [[nodiscard]] const DiscTrack *find_track(std::uint32_t lba) const noexcept;

  /// Reads 2048 bytes of user data for a data sector at `lba`.
  [[nodiscard]] bool read_sector_2048(std::uint32_t lba,
                                      std::span<std::uint8_t, 2048> out) const;

  /// Reads 2352 raw bytes for a data or CD-DA audio sector at `lba`.
  [[nodiscard]] bool read_sector_2352(std::uint32_t lba,
                                      std::span<std::uint8_t, 2352> out) const;

  /// Reads 96 bytes of R-W subchannel data for `lba` (zero-filled if absent).
  [[nodiscard]] bool read_subchannel_rw(std::uint32_t lba,
                                        std::span<std::uint8_t, 96> out) const;

  /// Checks whether sector 0 contains a valid Sega CD / Mega-CD header.
  [[nodiscard]] bool has_sega_cd_header() const;

  /// Parses MSF string "MM:SS:FF" into LBA frames (75 frames/sec).
  [[nodiscard]] static bool parse_msf(std::string_view text,
                                      std::uint32_t &out_frames) noexcept;

private:
  DiscLoadResult load_iso_or_bin(std::span<const std::uint8_t> bytes);
  DiscLoadResult load_cue_text(std::string_view cue_text,
                               const std::filesystem::path &base_dir,
                               std::span<const std::uint8_t> inline_bin);
  DiscLoadResult load_chd(std::span<const std::uint8_t> bytes);

  bool read_chd_unit(std::uint32_t unit_index,
                     std::span<std::uint8_t> out) const;
  bool decompress_chd_hunk(std::uint32_t hunk_index,
                           std::vector<std::uint8_t> &out) const;

  DiscContainerFormat format_{DiscContainerFormat::Unknown};
  std::uint32_t total_sectors_{0};
  std::vector<DiscTrack> tracks_;
  std::vector<std::vector<std::uint8_t>> files_;

  struct ChdState {
    bool active{false};
    std::uint32_t version{0};
    std::uint32_t hunk_bytes{0};
    std::uint32_t unit_bytes{0};
    std::uint32_t total_hunks{0};
    std::uint64_t logical_bytes{0};
    std::array<std::uint32_t, 4> compressors{};
    std::vector<std::uint8_t> raw_chd;
    struct MapEntry {
      std::uint8_t compression{0};
      std::uint64_t offset{0};
      std::uint32_t length{0};
    };
    std::vector<MapEntry> map;
  };
  ChdState chd_;
};

/// Returns true if `bytes` looks like a Mega-CD / Sega CD disc image
/// (CHD, ISO9660/SegaCD, BIN2352/SegaCD, or CUE sheet).
[[nodiscard]] bool
looks_like_megacd_disc(std::span<const std::uint8_t> bytes) noexcept;

} // namespace tessera::mcd
