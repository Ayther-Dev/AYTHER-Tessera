#pragma once

#include "languages.hpp"
#include "message_id.hpp"
#include <array>
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <tessera/tessera.h>

namespace tessera::cli::messages {

struct Texts {
  template <class... T>
    requires(sizeof...(T) == kLanguageCount &&
             (std::convertible_to<T, std::string_view> && ...))
  consteval Texts(T... text) : value{std::string_view{text}...} {
    for (const auto t : value) {
      if (t.empty())
        throw "empty catalog text";
    }
  }

  std::array<std::string_view, kLanguageCount> value;
};

struct Message {
  MessageId id;
  std::string_view key;
  Texts text;
};

std::span<const Message> catalog() noexcept;
std::string_view message_key(MessageId id) noexcept;
std::string_view message_text(MessageId id, Language language) noexcept;
std::optional<MessageId> status_message_id(tessera_status code) noexcept;

extern const std::string_view kSuffixCode;
extern const std::string_view kSuffixPhase;
extern const std::string_view kSuffixOs;
extern const std::string_view kSuffixEnd;

} // namespace tessera::cli::messages
