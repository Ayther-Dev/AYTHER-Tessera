#pragma once

#include <span>
#include <string>
#include <string_view>
#include <tessera/tessera.h>

namespace tessera::api {

struct StatusLabel {
  tessera_status code;
  std::string_view name;
  std::string_view label;
};

std::span<const StatusLabel> status_labels() noexcept;
std::string_view status_label(tessera_status code) noexcept;
std::string format_status(const tessera_context_v1 &context);

} // namespace tessera::api
