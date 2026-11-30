#pragma once

#include "languages.hpp"
#include "message_id.hpp"
#include <string>
#include <string_view>
#include <tessera/tessera.h>

namespace tessera::cli::messages {

struct ComposedStatus {
  std::string text;
  MessageId id;
};

ComposedStatus compose_status(const tessera_context_v1 &context,
                              Language language);
std::string_view out_of_memory_text(Language language) noexcept;

} // namespace tessera::cli::messages
