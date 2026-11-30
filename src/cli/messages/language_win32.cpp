#include "language.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <algorithm>

namespace tessera::cli::messages {

EnvResult read_win32_env(std::wstring_view name) noexcept {
  EnvResult result{};
  std::array<wchar_t, 32> name_buf{};
  const std::size_t copy_len = (std::min)(name.size(), name_buf.size() - 1);
  for (std::size_t i = 0; i < copy_len; ++i)
    name_buf[i] = name[i];
  name_buf[copy_len] = L'\0';

  SetLastError(0);
  const DWORD len =
      GetEnvironmentVariableW(name_buf.data(), result.buffer.data(),
                              static_cast<DWORD>(result.buffer.size()));
  if (len == 0) {
    if (GetLastError() == ERROR_ENVVAR_NOT_FOUND)
      result.status = EnvStatus::absent;
    else
      result.status = EnvStatus::empty;
    return result;
  }

  if (len >= result.buffer.size()) {
    result.status = EnvStatus::too_long;
    return result;
  }

  result.status = EnvStatus::value;
  result.length = static_cast<std::size_t>(len);
  return result;
}

} // namespace tessera::cli::messages
