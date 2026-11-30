#include "compose.hpp"
#include "catalog.hpp"
#include <array>
#include <charconv>
#include <concepts>

namespace tessera::cli::messages {

namespace {

template <std::integral T> void append_decimal(std::string &out, T value) {
  std::array<char, 32> buffer{};
  const auto [ptr, ec] =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  if (ec == std::errc{})
    out.append(buffer.data(), static_cast<std::size_t>(ptr - buffer.data()));
}

void append_cancelled(std::string &out, const tessera_context_v1 &context,
                      Language language) {
  const auto tmpl = message_text(MessageId::status_cancelled, language);
  std::size_t pos = 0;
  while (pos < tmpl.size()) {
    const auto next_t = tmpl.find("{t}", pos);
    const auto next_c = tmpl.find("{c}", pos);
    const auto next = next_t < next_c ? next_t : next_c;
    if (next == std::string_view::npos) {
      out.append(tmpl.substr(pos));
      break;
    }
    out.append(tmpl.substr(pos, next - pos));
    if (next == next_t) {
      append_decimal(out, context.transaction);
      pos = next + 3;
    } else {
      append_decimal(out, context.cancel_reason);
      pos = next + 3;
    }
  }
}

} // namespace

ComposedStatus compose_status(const tessera_context_v1 &context,
                              Language language) {
  const MessageId id =
      status_message_id(context.code).value_or(MessageId::status_unknown);
  std::string text(message_text(id, language));
  text.append(kSuffixCode);
  append_decimal(text, context.code);
  text.append(kSuffixPhase);
  append_decimal(text, context.phase);
  text.append(kSuffixOs);
  append_decimal(text, context.os_code);
  text.append(kSuffixEnd);
  if (context.flags & TESSERA_CONTEXT_CONTROL_CANCELLED)
    append_cancelled(text, context, language);
  return {.text = std::move(text), .id = id};
}

std::string_view out_of_memory_text(Language language) noexcept {
  return message_text(MessageId::out_of_memory, language);
}

} // namespace tessera::cli::messages
