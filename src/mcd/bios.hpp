#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace tessera::mcd {

enum class BiosRegion : std::uint8_t {
  Japan = 0,
  Usa = 1,
  Europe = 2,
};

struct BiosValidation {
  bool ok{false};
  std::string error_code;
  std::string message;
  BiosRegion region{BiosRegion::Usa};
};

inline constexpr std::size_t kBiosSizeBytes = 131072; // 128 KiB

/// Validates a user-supplied Mega-CD BIOS image in memory (RF-1.3).
/// Returns ok=true and detected region on success, or error_code
/// "bios.missing" / "bios.invalid" with a diagnostic message.
[[nodiscard]] BiosValidation validate_bios(std::span<const std::uint8_t> data);

/// Loads and validates a Mega-CD BIOS file from disk.
[[nodiscard]] BiosValidation
load_bios_file(const std::filesystem::path &path,
               std::vector<std::uint8_t> &out_bytes);

} // namespace tessera::mcd
