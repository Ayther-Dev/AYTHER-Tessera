#pragma once

#include "languages.hpp"
#include "message_id.hpp"
#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::cli::messages {

enum class EnvStatus : std::uint8_t { absent, empty, value, too_long };

struct EnvResult {
  EnvStatus status{EnvStatus::absent};
  std::array<wchar_t, 8> buffer{};
  std::size_t length{0};

  [[nodiscard]] std::wstring_view view() const noexcept {
    return {buffer.data(), length};
  }
};

using EnvReader = std::function<EnvResult(std::wstring_view)>;

struct LanguageResolution {
  Language language{kDefaultLanguage};
  std::vector<const wchar_t *> remaining;
  std::optional<MessageId> error;
};

LanguageResolution resolve_language(int argc, const wchar_t *const *argv,
                                    const EnvReader &env);

#ifdef _WIN32
EnvResult read_win32_env(std::wstring_view name) noexcept;
#endif

} // namespace tessera::cli::messages
