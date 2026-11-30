#include "mcd/disc_image.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>

namespace tessera::mcd {
namespace {

constexpr std::array<std::uint8_t, 8> kChdMagic = {'M', 'C', 'o', 'm',
                                                   'p', 'r', 'H', 'D'};
constexpr std::array<std::uint8_t, 12> kCdSync = {
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

std::uint16_t be16(std::span<const std::uint8_t> b, std::size_t off) noexcept {
  return static_cast<std::uint16_t>((static_cast<std::uint16_t>(b[off]) << 8) |
                                    b[off + 1]);
}

std::uint32_t be32(std::span<const std::uint8_t> b, std::size_t off) noexcept {
  return (static_cast<std::uint32_t>(b[off]) << 24) |
         (static_cast<std::uint32_t>(b[off + 1]) << 16) |
         (static_cast<std::uint32_t>(b[off + 2]) << 8) | b[off + 3];
}

std::uint64_t be48(std::span<const std::uint8_t> b, std::size_t off) noexcept {
  return (static_cast<std::uint64_t>(be16(b, off)) << 32) | be32(b, off + 2);
}

std::uint64_t be64(std::span<const std::uint8_t> b, std::size_t off) noexcept {
  return (static_cast<std::uint64_t>(be32(b, off)) << 32) | be32(b, off + 4);
}

std::uint32_t fourcc(const char (&s)[5]) noexcept {
  return (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[0])) << 24) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[1])) << 16) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[2])) << 8) |
         static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[3]));
}

bool has_sega_disc_signature(std::span<const std::uint8_t> sec0) noexcept {
  if (sec0.size() < 32) {
    return false;
  }
  const std::string_view text(reinterpret_cast<const char *>(sec0.data()), 16);
  return text.starts_with("SEGADISCSYSTEM") ||
         text.starts_with("SEGABOOTDISC") || text.starts_with("SEGADATADISC");
}

// Minimal RFC 1951 (Deflate) + RFC 1950 (zlib) decompressor in standard C++20.
struct BitReader {
  std::span<const std::uint8_t> src;
  std::size_t byte_pos{0};
  std::uint32_t bit_buf{0};
  int bit_cnt{0};

  bool ensure(int n) noexcept {
    while (bit_cnt < n) {
      if (byte_pos >= src.size()) {
        return false;
      }
      bit_buf |= static_cast<std::uint32_t>(src[byte_pos++]) << bit_cnt;
      bit_cnt += 8;
    }
    return true;
  }

  bool read_bits(int n, std::uint32_t &out) noexcept {
    if (!ensure(n)) {
      return false;
    }
    out = bit_buf & ((1U << n) - 1U);
    bit_buf >>= n;
    bit_cnt -= n;
    return true;
  }

  void align_byte() noexcept {
    const int drop = bit_cnt & 7;
    bit_buf >>= drop;
    bit_cnt -= drop;
  }

  bool read_aligned_u16(std::uint16_t &out) noexcept {
    align_byte();
    std::uint32_t lo = 0;
    std::uint32_t hi = 0;
    if (!read_bits(8, lo) || !read_bits(8, hi)) {
      return false;
    }
    out = static_cast<std::uint16_t>(lo | (hi << 8));
    return true;
  }
};

struct HuffTree {
  static constexpr int kMaxBits = 15;
  std::array<int, kMaxBits + 1> count{};
  std::vector<int> symbols;

  bool build(std::span<const int> lengths) {
    count.fill(0);
    for (int len : lengths) {
      if (len < 0 || len > kMaxBits) {
        return false;
      }
      if (len > 0) {
        ++count[static_cast<std::size_t>(len)];
      }
    }
    std::array<int, kMaxBits + 1> offsets{};
    int total = 0;
    for (int bits = 1; bits <= kMaxBits; ++bits) {
      offsets[static_cast<std::size_t>(bits)] = total;
      total += count[static_cast<std::size_t>(bits)];
    }
    symbols.assign(static_cast<std::size_t>(total), 0);
    for (int sym = 0; sym < static_cast<int>(lengths.size()); ++sym) {
      const int len = lengths[static_cast<std::size_t>(sym)];
      if (len > 0) {
        const std::size_t idx =
            static_cast<std::size_t>(offsets[static_cast<std::size_t>(len)]++);
        symbols[idx] = sym;
      }
    }
    return true;
  }

  bool decode(BitReader &br, int &out_sym) const noexcept {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= kMaxBits; ++len) {
      std::uint32_t bit = 0;
      if (!br.read_bits(1, bit)) {
        return false;
      }
      code |= static_cast<int>(bit);
      const int cnt = count[static_cast<std::size_t>(len)];
      if (code - cnt < first) {
        const std::size_t sym_idx =
            static_cast<std::size_t>(index + (code - first));
        if (sym_idx >= symbols.size()) {
          return false;
        }
        out_sym = symbols[sym_idx];
        return true;
      }
      index += cnt;
      first += cnt;
      first <<= 1;
      code <<= 1;
    }
    return false;
  }
};

bool inflate_raw(std::span<const std::uint8_t> src,
                 std::vector<std::uint8_t> &dst, std::size_t expected_size) {
  dst.clear();
  if (expected_size > 0) {
    dst.reserve(expected_size);
  }
  BitReader br{src};

  static constexpr std::array<int, 29> kLenBase = {
      3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static constexpr std::array<int, 29> kLenExtra = {
      0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static constexpr std::array<int, 30> kDistBase = {
      1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
      33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static constexpr std::array<int, 30> kDistExtra = {
      0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
      6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  static constexpr std::array<int, 19> kCodeOrder = {
      16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

  std::uint32_t bfinal = 0;
  do {
    std::uint32_t btype = 0;
    if (!br.read_bits(1, bfinal) || !br.read_bits(2, btype)) {
      return false;
    }
    if (btype == 0) {
      std::uint16_t len = 0;
      std::uint16_t nlen = 0;
      if (!br.read_aligned_u16(len) || !br.read_aligned_u16(nlen) ||
          static_cast<std::uint16_t>(~len) != nlen) {
        return false;
      }
      if (br.byte_pos + len > br.src.size()) {
        return false;
      }
      dst.insert(
          dst.end(), br.src.begin() + static_cast<std::ptrdiff_t>(br.byte_pos),
          br.src.begin() + static_cast<std::ptrdiff_t>(br.byte_pos + len));
      br.byte_pos += len;
    } else if (btype == 1 || btype == 2) {
      HuffTree lit_tree;
      HuffTree dist_tree;
      if (btype == 1) {
        std::array<int, 288> lit_lens{};
        for (int i = 0; i <= 143; ++i)
          lit_lens[static_cast<std::size_t>(i)] = 8;
        for (int i = 144; i <= 255; ++i)
          lit_lens[static_cast<std::size_t>(i)] = 9;
        for (int i = 256; i <= 279; ++i)
          lit_lens[static_cast<std::size_t>(i)] = 7;
        for (int i = 280; i <= 287; ++i)
          lit_lens[static_cast<std::size_t>(i)] = 8;
        std::array<int, 32> dist_lens{};
        dist_lens.fill(5);
        if (!lit_tree.build(lit_lens) || !dist_tree.build(dist_lens)) {
          return false;
        }
      } else {
        std::uint32_t hlit = 0;
        std::uint32_t hdist = 0;
        std::uint32_t hclen = 0;
        if (!br.read_bits(5, hlit) || !br.read_bits(5, hdist) ||
            !br.read_bits(4, hclen)) {
          return false;
        }
        const int num_lit = static_cast<int>(hlit) + 257;
        const int num_dist = static_cast<int>(hdist) + 1;
        const int num_cl = static_cast<int>(hclen) + 4;
        std::array<int, 19> cl_lens{};
        for (int i = 0; i < num_cl; ++i) {
          std::uint32_t v = 0;
          if (!br.read_bits(3, v)) {
            return false;
          }
          cl_lens[static_cast<std::size_t>(
              kCodeOrder[static_cast<std::size_t>(i)])] = static_cast<int>(v);
        }
        HuffTree cl_tree;
        if (!cl_tree.build(cl_lens)) {
          return false;
        }
        std::vector<int> all_lens(static_cast<std::size_t>(num_lit + num_dist),
                                  0);
        int idx = 0;
        while (idx < num_lit + num_dist) {
          int sym = 0;
          if (!cl_tree.decode(br, sym)) {
            return false;
          }
          if (sym < 16) {
            all_lens[static_cast<std::size_t>(idx++)] = sym;
          } else {
            int rep = 0;
            int val = 0;
            if (sym == 16) {
              if (idx == 0)
                return false;
              std::uint32_t e = 0;
              if (!br.read_bits(2, e))
                return false;
              rep = 3 + static_cast<int>(e);
              val = all_lens[static_cast<std::size_t>(idx - 1)];
            } else if (sym == 17) {
              std::uint32_t e = 0;
              if (!br.read_bits(3, e))
                return false;
              rep = 3 + static_cast<int>(e);
            } else {
              std::uint32_t e = 0;
              if (!br.read_bits(7, e))
                return false;
              rep = 11 + static_cast<int>(e);
            }
            if (idx + rep > num_lit + num_dist) {
              return false;
            }
            for (int r = 0; r < rep; ++r) {
              all_lens[static_cast<std::size_t>(idx++)] = val;
            }
          }
        }
        if (!lit_tree.build(std::span<const int>(all_lens).first(
                static_cast<std::size_t>(num_lit))) ||
            !dist_tree.build(std::span<const int>(all_lens).subspan(
                static_cast<std::size_t>(num_lit),
                static_cast<std::size_t>(num_dist)))) {
          return false;
        }
      }

      while (true) {
        int sym = 0;
        if (!lit_tree.decode(br, sym)) {
          return false;
        }
        if (sym < 256) {
          dst.push_back(static_cast<std::uint8_t>(sym));
        } else if (sym == 256) {
          break;
        } else {
          const int len_idx = sym - 257;
          if (len_idx < 0 || len_idx >= 29) {
            return false;
          }
          std::uint32_t extra = 0;
          if (kLenExtra[static_cast<std::size_t>(len_idx)] > 0 &&
              !br.read_bits(kLenExtra[static_cast<std::size_t>(len_idx)],
                            extra)) {
            return false;
          }
          const std::size_t length = static_cast<std::size_t>(
              kLenBase[static_cast<std::size_t>(len_idx)] +
              static_cast<int>(extra));
          int dsym = 0;
          if (!dist_tree.decode(br, dsym) || dsym < 0 || dsym >= 30) {
            return false;
          }
          std::uint32_t dextra = 0;
          if (kDistExtra[static_cast<std::size_t>(dsym)] > 0 &&
              !br.read_bits(kDistExtra[static_cast<std::size_t>(dsym)],
                            dextra)) {
            return false;
          }
          const std::size_t dist = static_cast<std::size_t>(
              kDistBase[static_cast<std::size_t>(dsym)] +
              static_cast<int>(dextra));
          if (dist == 0 || dist > dst.size()) {
            return false;
          }
          for (std::size_t i = 0; i < length; ++i) {
            dst.push_back(dst[dst.size() - dist]);
          }
        }
      }
    } else {
      return false;
    }
  } while (bfinal == 0);

  return true;
}

bool inflate_zlib(std::span<const std::uint8_t> src,
                  std::vector<std::uint8_t> &dst, std::size_t expected_size) {
  if (src.size() >= 2 && (src[0] & 0x0FU) == 8U &&
      (((static_cast<std::uint16_t>(src[0]) << 8) | src[1]) % 31U) == 0U) {
    const std::size_t hdr = (src[1] & 0x20U) ? 6U : 2U;
    if (src.size() > hdr && inflate_raw(src.subspan(hdr), dst, expected_size)) {
      return true;
    }
  }
  return inflate_raw(src, dst, expected_size);
}

std::string trim_copy(std::string_view s) {
  std::size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a])))
    ++a;
  std::size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
    --b;
  return std::string(s.substr(a, b - a));
}

std::string upper_copy(std::string_view s) {
  std::string out(s);
  for (char &c : out) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return out;
}

} // namespace

void DiscImage::clear() noexcept {
  format_ = DiscContainerFormat::Unknown;
  total_sectors_ = 0;
  tracks_.clear();
  files_.clear();
  chd_ = ChdState{};
}

bool DiscImage::parse_msf(std::string_view text,
                          std::uint32_t &out_frames) noexcept {
  std::uint32_t parts[3]{0, 0, 0};
  int idx = 0;
  std::uint32_t acc = 0;
  bool has_digit = false;
  for (char ch : text) {
    if (ch == ':') {
      if (!has_digit || idx >= 2)
        return false;
      parts[idx++] = acc;
      acc = 0;
      has_digit = false;
    } else if (ch >= '0' && ch <= '9') {
      acc = acc * 10U + static_cast<std::uint32_t>(ch - '0');
      has_digit = true;
    } else {
      return false;
    }
  }
  if (!has_digit || idx != 2 || parts[1] >= 60U || acc >= 75U) {
    return false;
  }
  parts[2] = acc;
  out_frames = (parts[0] * 60U + parts[1]) * 75U + parts[2];
  return true;
}

DiscLoadResult DiscImage::load_from_bytes(std::span<const std::uint8_t> bytes,
                                          std::string_view hint_name) {
  clear();
  if (bytes.empty()) {
    return {false, "disc.empty", "Disc image is empty."};
  }

  if (bytes.size() >= kChdMagic.size() &&
      std::equal(kChdMagic.begin(), kChdMagic.end(), bytes.begin())) {
    return load_chd(bytes);
  }

  std::string ext;
  if (const auto dot = hint_name.rfind('.'); dot != std::string_view::npos) {
    ext = upper_copy(hint_name.substr(dot));
  }
  if (ext == ".CUE" ||
      (bytes.size() < 65536 &&
       std::string_view(reinterpret_cast<const char *>(bytes.data()),
                        bytes.size())
               .find("TRACK ") != std::string_view::npos &&
       std::string_view(reinterpret_cast<const char *>(bytes.data()),
                        bytes.size())
               .find("FILE ") != std::string_view::npos)) {
    return load_cue_text(
        std::string_view(reinterpret_cast<const char *>(bytes.data()),
                         bytes.size()),
        {}, {});
  }

  return load_iso_or_bin(bytes);
}

DiscLoadResult DiscImage::load_from_file(const std::filesystem::path &path) {
  clear();
  if (path.empty() || !std::filesystem::exists(path)) {
    return {false, "disc.not_found", "Disc image file was not found."};
  }
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f) {
    return {false, "disc.open_failed", "Failed to open disc image file."};
  }
  const std::streamoff size = f.tellg();
  if (size <= 0) {
    return {false, "disc.empty", "Disc image file is empty."};
  }
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(size));
  f.seekg(0, std::ios::beg);
  if (!f.read(reinterpret_cast<char *>(buf.data()), size)) {
    return {false, "disc.read_failed", "Failed to read disc image file."};
  }

  const auto ext = upper_copy(path.extension().string());
  if (ext == ".CUE") {
    return load_cue_text(
        std::string_view(reinterpret_cast<const char *>(buf.data()),
                         buf.size()),
        path.parent_path(), {});
  }
  return load_from_bytes(buf, path.filename().string());
}

DiscLoadResult DiscImage::load_iso_or_bin(std::span<const std::uint8_t> bytes) {
  const bool looks_2352 =
      (bytes.size() >= 2352 && (bytes.size() % 2352 == 0) &&
       std::equal(kCdSync.begin(), kCdSync.end(), bytes.begin()));
  const bool looks_2048 = (bytes.size() >= 2048 && (bytes.size() % 2048 == 0));

  if (!looks_2352 && !looks_2048) {
    return {false, "disc.invalid_format",
            "Disc image size is not aligned to 2048 or 2352 byte sectors."};
  }

  files_.emplace_back(bytes.begin(), bytes.end());
  DiscTrack track{};
  track.track_number = 1;
  track.start_lba = 0;
  track.file_index = 0;
  track.byte_offset = 0;

  if (looks_2352) {
    format_ = DiscContainerFormat::Bin2352;
    track.mode = TrackMode::Mode1_2352;
    track.sector_size = 2352;
    track.sector_count = static_cast<std::uint32_t>(bytes.size() / 2352);
  } else {
    format_ = DiscContainerFormat::Iso2048;
    track.mode = TrackMode::Mode1_2048;
    track.sector_size = 2048;
    track.sector_count = static_cast<std::uint32_t>(bytes.size() / 2048);
  }

  total_sectors_ = track.sector_count;
  tracks_.push_back(track);
  return {true, {}, {}};
}

DiscLoadResult
DiscImage::load_cue_text(std::string_view cue_text,
                         const std::filesystem::path &base_dir,
                         std::span<const std::uint8_t> inline_bin) {
  format_ = DiscContainerFormat::Cue;
  if (!inline_bin.empty()) {
    files_.emplace_back(inline_bin.begin(), inline_bin.end());
  }

  std::istringstream iss{std::string(cue_text)};
  std::string line;
  std::size_t current_file_idx = 0;
  bool has_file = !inline_bin.empty();
  std::uint32_t running_lba = 0;
  DiscTrack *active_track = nullptr;
  std::uint32_t prev_file_sectors = 0;

  while (std::getline(iss, line)) {
    const std::string trimmed = trim_copy(line);
    if (trimmed.empty())
      continue;

    std::istringstream ls(trimmed);
    std::string kw;
    ls >> kw;
    const std::string kw_up = upper_copy(kw);

    if (kw_up == "FILE") {
      std::string fname;
      if (const auto q1 = trimmed.find('"'); q1 != std::string::npos) {
        const auto q2 = trimmed.find('"', q1 + 1);
        if (q2 == std::string::npos)
          return {false, "disc.invalid_cue", "Unterminated FILE quote in CUE."};
        fname = trimmed.substr(q1 + 1, q2 - q1 - 1);
      } else {
        ls >> fname;
      }
      if (inline_bin.empty()) {
        const auto full = base_dir.empty() ? std::filesystem::path(fname)
                                           : (base_dir / fname);
        std::ifstream bf(full, std::ios::binary | std::ios::ate);
        if (!bf) {
          return {false, "disc.missing_track_file",
                  "CUE referenced track file was not found: " + fname};
        }
        const std::streamoff bsz = bf.tellg();
        if (bsz <= 0) {
          return {false, "disc.empty_track_file",
                  "CUE referenced track file is empty: " + fname};
        }
        std::vector<std::uint8_t> fdata(static_cast<std::size_t>(bsz));
        bf.seekg(0, std::ios::beg);
        if (!bf.read(reinterpret_cast<char *>(fdata.data()), bsz)) {
          return {false, "disc.read_failed",
                  "Failed to read CUE track file: " + fname};
        }
        current_file_idx = files_.size();
        files_.push_back(std::move(fdata));
      } else {
        current_file_idx = 0;
      }
      has_file = true;
      prev_file_sectors = 0;
    } else if (kw_up == "TRACK") {
      if (!has_file) {
        return {false, "disc.invalid_cue", "TRACK before FILE in CUE."};
      }
      int tnum = 0;
      std::string tmode;
      ls >> tnum >> tmode;
      const std::string mode_up = upper_copy(tmode);
      DiscTrack tr{};
      tr.track_number = static_cast<std::uint8_t>(std::clamp(tnum, 1, 99));
      tr.file_index = current_file_idx;
      if (mode_up == "MODE1/2048") {
        tr.mode = TrackMode::Mode1_2048;
        tr.sector_size = 2048;
      } else if (mode_up == "MODE1/2352") {
        tr.mode = TrackMode::Mode1_2352;
        tr.sector_size = 2352;
      } else if (mode_up == "MODE2/2352") {
        tr.mode = TrackMode::Mode2_2352;
        tr.sector_size = 2352;
      } else if (mode_up == "AUDIO") {
        tr.mode = TrackMode::Audio;
        tr.sector_size = 2352;
      } else {
        return {false, "disc.unsupported_track_mode",
                "Unsupported CUE track mode: " + tmode};
      }
      tracks_.push_back(tr);
      active_track = &tracks_.back();
    } else if (kw_up == "INDEX" && active_track) {
      int idx_num = 0;
      std::string msf;
      ls >> idx_num >> msf;
      std::uint32_t frames = 0;
      if (!parse_msf(msf, frames)) {
        return {false, "disc.invalid_cue", "Invalid MSF in CUE INDEX."};
      }
      if (idx_num == 1) {
        active_track->byte_offset =
            static_cast<std::uint64_t>(frames) * active_track->sector_size;
        if (tracks_.size() >= 2) {
          auto &prev = tracks_[tracks_.size() - 2];
          if (prev.file_index == active_track->file_index) {
            const std::uint32_t prev_end_in_file = frames;
            if (prev_end_in_file > prev_file_sectors) {
              prev.sector_count = prev_end_in_file - prev_file_sectors;
              running_lba = prev.start_lba + prev.sector_count;
            }
          }
        }
        active_track->start_lba = running_lba;
        prev_file_sectors = frames;
      }
    } else if (kw_up == "PREGAP" && active_track) {
      std::string msf;
      ls >> msf;
      std::uint32_t frames = 0;
      if (parse_msf(msf, frames)) {
        active_track->pregap_frames = frames;
      }
    }
  }

  if (tracks_.empty()) {
    return {false, "disc.invalid_cue", "CUE sheet defines no tracks."};
  }

  // Finalize sector counts for the last track of each file.
  for (std::size_t i = 0; i < tracks_.size(); ++i) {
    auto &tr = tracks_[i];
    if (tr.sector_count == 0 && tr.file_index < files_.size()) {
      const std::uint64_t fbytes = files_[tr.file_index].size();
      if (fbytes > tr.byte_offset) {
        tr.sector_count = static_cast<std::uint32_t>((fbytes - tr.byte_offset) /
                                                     tr.sector_size);
      }
    }
    if (i == 0) {
      tr.start_lba = 0;
    } else {
      tr.start_lba = tracks_[i - 1].start_lba + tracks_[i - 1].sector_count;
    }
    total_sectors_ = tr.start_lba + tr.sector_count;
  }

  return total_sectors_ > 0
             ? DiscLoadResult{true, {}, {}}
             : DiscLoadResult{false, "disc.empty", "CUE disc has 0 sectors."};
}

DiscLoadResult DiscImage::load_chd(std::span<const std::uint8_t> bytes) {
  if (bytes.size() < 108) {
    return {false, "disc.invalid_chd", "CHD header is truncated."};
  }
  const std::uint32_t hdr_len = be32(bytes, 8);
  const std::uint32_t version = be32(bytes, 12);
  if ((version == 4 && hdr_len != 108) || (version == 5 && hdr_len != 124) ||
      (version != 4 && version != 5) || bytes.size() < hdr_len) {
    return {false, "disc.unsupported_chd",
            "Only CHD v4 and v5 containers are supported."};
  }

  format_ = DiscContainerFormat::Chd;
  chd_.active = true;
  chd_.version = version;
  chd_.raw_chd.assign(bytes.begin(), bytes.end());

  std::uint64_t map_offset = 0;
  std::uint64_t meta_offset = 0;

  if (version == 4) {
    const std::uint32_t comp = be32(bytes, 20);
    chd_.total_hunks = be32(bytes, 24);
    chd_.logical_bytes = be64(bytes, 28);
    meta_offset = be64(bytes, 36);
    chd_.hunk_bytes = be32(bytes, 44);
    chd_.unit_bytes = 2448;
    if (comp == 1) {
      chd_.compressors[0] = fourcc("zlib");
    } else if (comp == 0) {
      chd_.compressors[0] = 0;
    } else {
      return {false, "disc.unsupported_chd_codec",
              "Unsupported CHD v4 compression method."};
    }
    map_offset = 108;
    const std::size_t map_size =
        static_cast<std::size_t>(chd_.total_hunks) * 16;
    if (map_offset + map_size > bytes.size()) {
      return {false, "disc.invalid_chd", "CHD v4 hunk map is truncated."};
    }
    chd_.map.resize(chd_.total_hunks);
    for (std::uint32_t i = 0; i < chd_.total_hunks; ++i) {
      const std::size_t off = static_cast<std::size_t>(map_offset) + i * 16;
      chd_.map[i].offset = be64(bytes, off);
      const std::uint32_t len_flags = be32(bytes, off + 12);
      chd_.map[i].length = len_flags & 0x00FFFFFFU;
      const std::uint8_t type =
          static_cast<std::uint8_t>((len_flags >> 24) & 0x0FU);
      chd_.map[i].compression = (type == 1) ? 0U : 4U; // 0=codec0, 4=none
    }
  } else {
    for (int i = 0; i < 4; ++i) {
      chd_.compressors[static_cast<std::size_t>(i)] =
          be32(bytes, 16 + static_cast<std::size_t>(i) * 4);
    }
    chd_.logical_bytes = be64(bytes, 32);
    map_offset = be64(bytes, 40);
    meta_offset = be64(bytes, 48);
    chd_.hunk_bytes = be32(bytes, 56);
    chd_.unit_bytes = be32(bytes, 60);
    if (chd_.hunk_bytes == 0 || chd_.unit_bytes == 0) {
      return {false, "disc.invalid_chd", "CHD v5 geometry is invalid."};
    }
    chd_.total_hunks = static_cast<std::uint32_t>(
        (chd_.logical_bytes + chd_.hunk_bytes - 1) / chd_.hunk_bytes);

    const bool compressed = (chd_.compressors[0] != 0);
    chd_.map.resize(chd_.total_hunks);
    if (!compressed) {
      if (map_offset + static_cast<std::uint64_t>(chd_.total_hunks) * 4 >
          bytes.size()) {
        return {false, "disc.invalid_chd", "CHD v5 raw map is truncated."};
      }
      for (std::uint32_t i = 0; i < chd_.total_hunks; ++i) {
        const std::uint32_t raw_idx =
            be32(bytes, static_cast<std::size_t>(map_offset) + i * 4);
        chd_.map[i].compression = 4; // none
        chd_.map[i].offset =
            static_cast<std::uint64_t>(raw_idx) * chd_.hunk_bytes;
        chd_.map[i].length = chd_.hunk_bytes;
      }
    } else {
      if (map_offset + static_cast<std::uint64_t>(chd_.total_hunks) * 12 >
          bytes.size()) {
        return {false, "disc.invalid_chd",
                "CHD v5 compressed map is truncated."};
      }
      for (std::uint32_t i = 0; i < chd_.total_hunks; ++i) {
        const std::size_t off = static_cast<std::size_t>(map_offset) + i * 12;
        chd_.map[i].compression = bytes[off];
        chd_.map[i].length =
            (static_cast<std::uint32_t>(bytes[off + 1]) << 16) |
            (static_cast<std::uint32_t>(bytes[off + 2]) << 8) | bytes[off + 3];
        chd_.map[i].offset = be48(bytes, off + 4);
      }
    }
  }

  // Parse CD metadata entries (CHTR / CHT2) if present.
  std::uint64_t cur_meta = meta_offset;
  std::uint32_t lba_cursor = 0;
  while (cur_meta != 0 && cur_meta + 16 <= bytes.size()) {
    const std::size_t m = static_cast<std::size_t>(cur_meta);
    const std::uint32_t tag = be32(bytes, m);
    const std::uint32_t len_flags = be32(bytes, m + 4);
    const std::uint32_t mlen = len_flags & 0x00FFFFFFU;
    const std::uint64_t next_meta = be64(bytes, m + 8);
    if (m + 16 + mlen <= bytes.size() &&
        (tag == fourcc("CHTR") || tag == fourcc("CHT2"))) {
      const std::string meta_str(
          reinterpret_cast<const char *>(bytes.data() + m + 16), mlen);
      DiscTrack tr{};
      tr.track_number = static_cast<std::uint8_t>(tracks_.size() + 1);
      tr.start_lba = lba_cursor;
      tr.sector_size = 2352;
      tr.subchannel_size = (chd_.unit_bytes >= 2448) ? 96U : 0U;
      if (meta_str.find("TYPE:MODE1_RAW") != std::string::npos) {
        tr.mode = TrackMode::Mode1_2352;
      } else if (meta_str.find("TYPE:MODE1") != std::string::npos) {
        tr.mode = TrackMode::Mode1_2048;
        tr.sector_size = 2048;
      } else if (meta_str.find("TYPE:MODE2") != std::string::npos) {
        tr.mode = TrackMode::Mode2_2352;
      } else if (meta_str.find("TYPE:AUDIO") != std::string::npos) {
        tr.mode = TrackMode::Audio;
      }
      if (const auto fpos = meta_str.find("FRAMES:");
          fpos != std::string::npos) {
        std::uint32_t frames = 0;
        for (std::size_t k = fpos + 7;
             k < meta_str.size() &&
             std::isdigit(static_cast<unsigned char>(meta_str[k]));
             ++k) {
          frames = frames * 10U + static_cast<std::uint32_t>(meta_str[k] - '0');
        }
        tr.sector_count = frames;
        lba_cursor += frames;
      }
      tracks_.push_back(tr);
    }
    cur_meta = next_meta;
  }

  if (tracks_.empty()) {
    DiscTrack tr{};
    tr.track_number = 1;
    tr.start_lba = 0;
    tr.mode = (chd_.unit_bytes == 2048) ? TrackMode::Mode1_2048
                                        : TrackMode::Mode1_2352;
    tr.sector_size = (chd_.unit_bytes == 2048) ? 2048U : 2352U;
    tr.subchannel_size = (chd_.unit_bytes >= 2448) ? 96U : 0U;
    tr.sector_count =
        static_cast<std::uint32_t>(chd_.logical_bytes / chd_.unit_bytes);
    tracks_.push_back(tr);
    total_sectors_ = tr.sector_count;
  } else {
    total_sectors_ = lba_cursor;
  }

  return total_sectors_ > 0
             ? DiscLoadResult{true, {}, {}}
             : DiscLoadResult{false, "disc.empty", "CHD disc has 0 sectors."};
}

bool DiscImage::decompress_chd_hunk(std::uint32_t hunk_index,
                                    std::vector<std::uint8_t> &out) const {
  if (!chd_.active || hunk_index >= chd_.map.size()) {
    return false;
  }
  const auto &e = chd_.map[hunk_index];
  if (e.compression == 5) { // COMPRESSION_SELF
    return decompress_chd_hunk(static_cast<std::uint32_t>(e.offset), out);
  }
  if (e.offset + e.length > chd_.raw_chd.size()) {
    return false;
  }
  const auto src = std::span<const std::uint8_t>(chd_.raw_chd)
                       .subspan(static_cast<std::size_t>(e.offset), e.length);

  if (e.compression == 4) { // COMPRESSION_NONE
    out.assign(src.begin(), src.end());
    if (out.size() < chd_.hunk_bytes) {
      out.resize(chd_.hunk_bytes, 0);
    }
    return true;
  }

  if (e.compression < 4) {
    const std::uint32_t codec = chd_.compressors[e.compression];
    if (codec == fourcc("zlib")) {
      return inflate_zlib(src, out, chd_.hunk_bytes);
    }
    if (codec == fourcc("cdzl")) {
      // CDZL: deflate stream for sector payloads; inflate raw/zlib.
      return inflate_zlib(src, out, chd_.hunk_bytes);
    }
  }

  return false;
}

bool DiscImage::read_chd_unit(std::uint32_t unit_index,
                              std::span<std::uint8_t> out) const {
  if (!chd_.active || chd_.unit_bytes == 0 || chd_.hunk_bytes == 0) {
    return false;
  }
  const std::uint32_t units_per_hunk = chd_.hunk_bytes / chd_.unit_bytes;
  if (units_per_hunk == 0) {
    return false;
  }
  const std::uint32_t hunk_idx = unit_index / units_per_hunk;
  const std::uint32_t unit_in_hunk = unit_index % units_per_hunk;
  std::vector<std::uint8_t> hunk;
  if (!decompress_chd_hunk(hunk_idx, hunk)) {
    return false;
  }
  const std::size_t off =
      static_cast<std::size_t>(unit_in_hunk) * chd_.unit_bytes;
  if (off + out.size() > hunk.size()) {
    return false;
  }
  std::copy_n(hunk.begin() + static_cast<std::ptrdiff_t>(off), out.size(),
              out.begin());
  return true;
}

const DiscTrack *DiscImage::find_track(std::uint32_t lba) const noexcept {
  for (const auto &tr : tracks_) {
    if (lba >= tr.start_lba && lba < tr.start_lba + tr.sector_count) {
      return &tr;
    }
  }
  return nullptr;
}

bool DiscImage::read_sector_2352(std::uint32_t lba,
                                 std::span<std::uint8_t, 2352> out) const {
  const DiscTrack *tr = find_track(lba);
  if (!tr) {
    return false;
  }
  if (chd_.active) {
    std::vector<std::uint8_t> unit(chd_.unit_bytes);
    if (!read_chd_unit(lba, unit)) {
      return false;
    }
    if (tr->mode == TrackMode::Mode1_2048 || chd_.unit_bytes == 2048) {
      std::fill(out.begin(), out.end(), std::uint8_t{0});
      std::copy(kCdSync.begin(), kCdSync.end(), out.begin());
      out[15] = 0x01;
      std::copy_n(unit.begin(), 2048, out.begin() + 16);
      return true;
    }
    std::copy_n(unit.begin(), 2352, out.begin());
    return true;
  }

  if (tr->file_index >= files_.size()) {
    return false;
  }
  const auto &f = files_[tr->file_index];
  const std::uint64_t rel_sector = lba - tr->start_lba;
  const std::uint64_t off = tr->byte_offset + rel_sector * tr->sector_size;
  if (off + tr->sector_size > f.size()) {
    return false;
  }
  if (tr->sector_size == 2048) {
    std::fill(out.begin(), out.end(), std::uint8_t{0});
    std::copy(kCdSync.begin(), kCdSync.end(), out.begin());
    out[15] = 0x01;
    std::copy_n(f.begin() + static_cast<std::ptrdiff_t>(off), 2048,
                out.begin() + 16);
    return true;
  }
  std::copy_n(f.begin() + static_cast<std::ptrdiff_t>(off), 2352, out.begin());
  return true;
}

bool DiscImage::read_sector_2048(std::uint32_t lba,
                                 std::span<std::uint8_t, 2048> out) const {
  const DiscTrack *tr = find_track(lba);
  if (!tr || tr->mode == TrackMode::Audio) {
    return false;
  }
  if (chd_.active) {
    std::vector<std::uint8_t> unit(chd_.unit_bytes);
    if (!read_chd_unit(lba, unit)) {
      return false;
    }
    const std::size_t off =
        (tr->mode == TrackMode::Mode1_2048 || chd_.unit_bytes == 2048) ? 0U
        : (tr->mode == TrackMode::Mode2_2352)                          ? 24U
                                                                       : 16U;
    if (off + 2048 > unit.size()) {
      return false;
    }
    std::copy_n(unit.begin() + static_cast<std::ptrdiff_t>(off), 2048,
                out.begin());
    return true;
  }

  if (tr->file_index >= files_.size()) {
    return false;
  }
  const auto &f = files_[tr->file_index];
  const std::uint64_t rel_sector = lba - tr->start_lba;
  const std::uint64_t off = tr->byte_offset + rel_sector * tr->sector_size;
  if (off + tr->sector_size > f.size()) {
    return false;
  }
  const std::size_t payload_off = (tr->sector_size == 2048)             ? 0U
                                  : (tr->mode == TrackMode::Mode2_2352) ? 24U
                                                                        : 16U;
  std::copy_n(f.begin() + static_cast<std::ptrdiff_t>(off + payload_off), 2048,
              out.begin());
  return true;
}

bool DiscImage::read_subchannel_rw(std::uint32_t lba,
                                   std::span<std::uint8_t, 96> out) const {
  std::fill(out.begin(), out.end(), std::uint8_t{0});
  const DiscTrack *tr = find_track(lba);
  if (!tr) {
    return false;
  }
  if (chd_.active && chd_.unit_bytes >= 2448) {
    std::vector<std::uint8_t> unit(chd_.unit_bytes);
    if (!read_chd_unit(lba, unit)) {
      return false;
    }
    std::copy_n(unit.begin() + 2352, 96, out.begin());
  }
  return true;
}

bool DiscImage::has_sega_cd_header() const {
  std::array<std::uint8_t, 2048> sec0{};
  if (!read_sector_2048(0, sec0)) {
    return false;
  }
  return has_sega_disc_signature(sec0);
}

bool looks_like_megacd_disc(std::span<const std::uint8_t> bytes) noexcept {
  if (bytes.size() >= kChdMagic.size() &&
      std::equal(kChdMagic.begin(), kChdMagic.end(), bytes.begin())) {
    return true;
  }
  if (bytes.size() >= 2048 && (bytes.size() % 2048 == 0) &&
      has_sega_disc_signature(bytes.subspan(0, 2048))) {
    return true;
  }
  if (bytes.size() >= 2352 && (bytes.size() % 2352 == 0) &&
      std::equal(kCdSync.begin(), kCdSync.end(), bytes.begin()) &&
      has_sega_disc_signature(bytes.subspan(16, 2048))) {
    return true;
  }
  if (bytes.size() < 65536) {
    const std::string_view sv(reinterpret_cast<const char *>(bytes.data()),
                              bytes.size());
    if (sv.find("FILE ") != std::string_view::npos &&
        sv.find("TRACK ") != std::string_view::npos) {
      return true;
    }
  }
  return false;
}

} // namespace tessera::mcd
