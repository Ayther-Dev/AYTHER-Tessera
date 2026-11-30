#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::cli::messages {

enum class Language : std::uint8_t { en, es, count_ };

struct LanguageInfo {
  std::wstring_view code; // compared with argv and TESSERA_LANG
  std::string_view tag;   // written to "lang"; docs table columns
};

inline constexpr std::array kLanguages{LanguageInfo{L"en", "en"},
                                       LanguageInfo{L"es", "es"}};
static_assert(kLanguages.size() == static_cast<std::size_t>(Language::count_));

inline constexpr std::size_t kLanguageCount = kLanguages.size();
inline constexpr Language kDefaultLanguage = Language::en;

} // namespace tessera::cli::messages
