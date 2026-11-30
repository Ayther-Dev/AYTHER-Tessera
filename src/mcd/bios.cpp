#include "mcd/bios.hpp"

#include <algorithm>
#include <fstream>

namespace tessera::mcd {
namespace {

std::uint32_t read_be32(std::span<const std::uint8_t> data, std::size_t off) {
  return (static_cast<std::uint32_t>(data[off]) << 24) |
         (static_cast<std::uint32_t>(data[off + 1]) << 16) |
         (static_cast<std::uint32_t>(data[off + 2]) << 8) |
         static_cast<std::uint32_t>(data[off + 3]);
}

BiosRegion detect_bios_region(std::span<const std::uint8_t> data) {
  if (data.size() >= 0x200) {
    for (std::size_t i = 0x1F0; i < 0x200; ++i) {
      const char ch = static_cast<char>(data[i]);
      if (ch == 'J') {
        return BiosRegion::Japan;
      }
      if (ch == 'E') {
        return BiosRegion::Europe;
      }
      if (ch == 'U') {
        return BiosRegion::Usa;
      }
    }
  }
  return BiosRegion::Usa;
}

} // namespace

BiosValidation validate_bios(std::span<const std::uint8_t> data) {
  if (data.empty()) {
    return {false, "bios.missing",
            "Mega-CD BIOS is missing; configure a valid 128 KiB BIOS image.",
            BiosRegion::Usa};
  }

  if (data.size() != kBiosSizeBytes) {
    return {false, "bios.invalid",
            "Mega-CD BIOS size is invalid; expected 131072 bytes (128 KiB).",
            BiosRegion::Usa};
  }

  // Verify basic 68000 reset vector and Sega header signature at $100.
  const std::uint32_t initial_sp = read_be32(data, 0) & 0x00FFFFFFU;
  const std::uint32_t initial_pc = read_be32(data, 4) & 0x00FFFFFFU;
  if ((initial_sp & 1U) != 0U || (initial_pc & 1U) != 0U ||
      initial_pc < 0x0200U || initial_pc >= kBiosSizeBytes) {
    return {false, "bios.invalid",
            "Mega-CD BIOS has an invalid 68000 reset vector.",
            BiosRegion::Usa};
  }

  const bool has_sega = data[0x100] == 'S' && data[0x101] == 'E' &&
                        data[0x102] == 'G' && data[0x103] == 'A';
  if (!has_sega) {
    return {false, "bios.invalid",
            "Mega-CD BIOS is missing the SEGA header signature.",
            BiosRegion::Usa};
  }

  return {true, {}, {}, detect_bios_region(data)};
}

BiosValidation load_bios_file(const std::filesystem::path &path,
                              std::vector<std::uint8_t> &out_bytes) {
  out_bytes.clear();
  if (path.empty() || !std::filesystem::exists(path)) {
    return {false, "bios.missing",
            "Mega-CD BIOS file was not found; configure it in Settings.",
            BiosRegion::Usa};
  }

  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file) {
    return {false, "bios.invalid",
            "Mega-CD BIOS file could not be opened for reading.",
            BiosRegion::Usa};
  }

  const std::streamoff size = file.tellg();
  if (size <= 0 || size > static_cast<std::streamoff>(kBiosSizeBytes * 4)) {
    return validate_bios({});
  }

  out_bytes.resize(static_cast<std::size_t>(size));
  file.seekg(0, std::ios::beg);
  if (!file.read(reinterpret_cast<char *>(out_bytes.data()), size)) {
    out_bytes.clear();
    return {false, "bios.invalid",
            "Failed to read Mega-CD BIOS file bytes.",
            BiosRegion::Usa};
  }

  auto result = validate_bios(out_bytes);
  if (!result.ok) {
    out_bytes.clear();
  }
  return result;
}

} // namespace tessera::mcd
