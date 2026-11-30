#pragma once

#include <windows.h>

#include <cwchar>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::test_support {

struct EnvironmentStringsGuard {
  LPWCH ptr{nullptr};
  EnvironmentStringsGuard() : ptr(GetEnvironmentStringsW()) {}
  EnvironmentStringsGuard(const EnvironmentStringsGuard &) = delete;
  EnvironmentStringsGuard &operator=(const EnvironmentStringsGuard &) = delete;
  ~EnvironmentStringsGuard() {
    if (ptr != nullptr)
      FreeEnvironmentStringsW(ptr);
  }
};

inline std::vector<wchar_t> build_child_environment(
    std::optional<std::wstring_view> tessera_lang = std::nullopt) {
  std::vector<wchar_t> block;
  const EnvironmentStringsGuard env;
  if (env.ptr != nullptr) {
    const wchar_t *cursor = env.ptr;
    while (*cursor != L'\0') {
      const std::wstring_view entry(cursor);
      const bool is_tessera_lang =
          entry.size() >= 13 &&
          _wcsnicmp(entry.data(), L"TESSERA_LANG=", 13) == 0;
      if (!is_tessera_lang) {
        block.insert(block.end(), entry.begin(), entry.end());
        block.push_back(L'\0');
      }
      cursor += entry.size() + 1;
    }
  }
  if (tessera_lang.has_value()) {
    constexpr std::wstring_view prefix = L"TESSERA_LANG=";
    block.insert(block.end(), prefix.begin(), prefix.end());
    block.insert(block.end(), tessera_lang->begin(), tessera_lang->end());
    block.push_back(L'\0');
  }
  block.push_back(L'\0');
  return block;
}

} // namespace tessera::test_support
