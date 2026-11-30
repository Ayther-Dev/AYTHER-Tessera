#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "api/status_labels.hpp"
#include "cli/messages/catalog.hpp"
#include "cli/messages/compose.hpp"
#include "cli/messages/languages.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <locale>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <string_view>

namespace {

using namespace tessera::cli::messages;

std::map<std::string, tessera_status> extract_header_status_codes() {
  const auto header_path =
      std::filesystem::path(TESSERA_SOURCE_DIR) / "include/tessera/tessera.h";
  std::ifstream input(header_path);
  REQUIRE(input.is_open());

  const std::regex pattern(
      R"(^#define (TESSERA_[A-Z0-9_]+) (\(?-?)INT32_C\((\d+)\)\)?)");
  std::map<std::string, tessera_status> codes;
  std::string line;
  while (std::getline(input, line)) {
    std::smatch match;
    if (std::regex_search(line, match, pattern)) {
      const bool negative = match[2].str().find('-') != std::string::npos;
      const auto magnitude = std::stoll(match[3].str());
      const auto value =
          static_cast<tessera_status>(negative ? -magnitude : magnitude);
      codes.emplace(match[1].str(), value);
    }
  }
  return codes;
}

#ifdef _WIN32
struct GlobalLocaleGuard {
  std::locale previous;
  explicit GlobalLocaleGuard(const std::locale &next)
      : previous(std::locale::global(next)) {}
  ~GlobalLocaleGuard() { std::locale::global(previous); }
};
#endif

} // namespace

TEST_CASE("T10-MSG-1: tessera.h status codes match API table and catalog") {
  const auto codes = extract_header_status_codes();
  REQUIRE(codes.size() == 33);
  CHECK(codes.at("TESSERA_END_OF_TRACE") == 1);
  CHECK(codes.at("TESSERA_BIOS_INVALID") == -31);

  const auto labels = tessera::api::status_labels();
  CHECK(labels.size() == codes.size());

  std::set<std::string_view> seen_names;
  for (const auto &entry : labels) {
    const auto name_str = std::string(entry.name);
    REQUIRE(codes.contains(name_str));
    CHECK(codes.at(name_str) == entry.code);
    CHECK_FALSE(entry.label.empty());
    CHECK(seen_names.insert(entry.name).second);
  }

  for (const auto &[name, code] : codes) {
    INFO("Checking status code: " << name);
    const auto msg_id = status_message_id(code);
    REQUIRE(msg_id.has_value());
    const auto key = message_key(*msg_id);
    CHECK(key.starts_with("cli.status."));
  }

  const auto entries = catalog();
  REQUIRE(entries.size() == static_cast<std::size_t>(MessageId::count_));

  const std::regex id_regex(R"(^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)+$)");
  std::set<std::string_view> seen_keys;
  std::set<tessera_status> mapped_codes;
  for (const auto &[name, code] : codes) {
    (void)name;
    mapped_codes.insert(code);
  }

  for (std::size_t i = 0; i < entries.size(); ++i) {
    const auto &entry = entries[i];
    CHECK(entry.id == static_cast<MessageId>(i));
    CHECK(entry.key.size() <= 64);
    CHECK(entry.key.starts_with("cli."));
    CHECK(std::regex_match(entry.key.begin(), entry.key.end(), id_regex));
    CHECK(seen_keys.insert(entry.key).second);

    for (std::size_t lang_idx = 0; lang_idx < kLanguageCount; ++lang_idx) {
      CHECK_FALSE(entry.text.value[lang_idx].empty());
    }

    if (entry.key.starts_with("cli.status.") &&
        entry.key != "cli.status.unknown" &&
        entry.key != "cli.status.cancelled") {
      bool found = false;
      for (const auto code : mapped_codes) {
        if (status_message_id(code) == entry.id) {
          found = true;
          break;
        }
      }
      INFO("Unmapped cli.status.* key: " << entry.key);
      CHECK(found);
    }
  }
}

TEST_CASE("T10-MSG-3: compose_status formats known, unknown and cancelled") {
  std::string expected_suffix_known;
  std::string expected_suffix_unknown;
  std::string expected_suffix_cancelled;

  for (std::size_t i = 0; i < kLanguageCount; ++i) {
    const auto lang = static_cast<Language>(i);
    INFO("Language tag: " << kLanguages[i].tag);

    {
      tessera_context_v1 ctx{};
      ctx.code = TESSERA_INVALID_ARGUMENT;
      ctx.phase = TESSERA_PHASE_VALIDATE;
      ctx.os_code = 5;
      const auto composed = compose_status(ctx, lang);
      CHECK(composed.id == MessageId::status_invalid_argument);
      const auto label = message_text(MessageId::status_invalid_argument, lang);
      REQUIRE(composed.text.starts_with(label));
      const auto suffix = composed.text.substr(label.size());
      CHECK(suffix == " (code=-1, phase=1, os=5)");
      if (i == 0)
        expected_suffix_known = suffix;
      else
        CHECK(suffix == expected_suffix_known);
    }

    {
      tessera_context_v1 ctx{};
      ctx.code = 12345;
      ctx.phase = TESSERA_PHASE_READ;
      ctx.os_code = 99;
      const auto composed = compose_status(ctx, lang);
      CHECK(composed.id == MessageId::status_unknown);
      const auto label = message_text(MessageId::status_unknown, lang);
      REQUIRE(composed.text.starts_with(label));
      const auto suffix = composed.text.substr(label.size());
      CHECK(suffix == " (code=12345, phase=6, os=99)");
      if (i == 0)
        expected_suffix_unknown = suffix;
      else
        CHECK(suffix == expected_suffix_unknown);
    }

    {
      tessera_context_v1 ctx{};
      ctx.code = TESSERA_CONTROL_PENDING;
      ctx.phase = TESSERA_PHASE_STEP;
      ctx.os_code = 0;
      ctx.flags = TESSERA_CONTEXT_CONTROL_CANCELLED;
      ctx.transaction = (std::numeric_limits<std::uint64_t>::max)();
      ctx.cancel_reason = (std::numeric_limits<std::uint32_t>::max)();
      const auto composed = compose_status(ctx, lang);
      CHECK(composed.id == MessageId::status_control_pending);
      const auto label = message_text(MessageId::status_control_pending, lang);
      REQUIRE(composed.text.starts_with(label));
      const auto rest = composed.text.substr(label.size());
      const std::string tech_suffix = " (code=-19, phase=4, os=0)";
      REQUIRE(rest.starts_with(tech_suffix));
      if (i == 0)
        expected_suffix_cancelled = tech_suffix;
      else
        CHECK(tech_suffix == expected_suffix_cancelled);
      const auto cancel_part = rest.substr(tech_suffix.size());
      CHECK(cancel_part.find("18446744073709551615") != std::string::npos);
      CHECK(cancel_part.find("4294967295") != std::string::npos);
      CHECK(cancel_part.find("{t}") == std::string::npos);
      CHECK(cancel_part.find("{c}") == std::string::npos);
    }
  }
}

#ifdef _WIN32
TEST_CASE("T10-MSG-4: compose_status is independent of C++ global locale") {
  const GlobalLocaleGuard guard(std::locale("en-US"));
  tessera_context_v1 ctx{};
  ctx.code = 1234567;
  ctx.phase = 10000;
  ctx.os_code = 20000;
  ctx.flags = TESSERA_CONTEXT_CONTROL_CANCELLED;
  ctx.transaction = 1234567890ULL;
  ctx.cancel_reason = 987654U;

  for (std::size_t i = 0; i < kLanguageCount; ++i) {
    const auto lang = static_cast<Language>(i);
    const auto composed = compose_status(ctx, lang);
    CHECK(composed.text.find("1234567") != std::string::npos);
    CHECK(composed.text.find("10000") != std::string::npos);
    CHECK(composed.text.find("20000") != std::string::npos);
    CHECK(composed.text.find("1234567890") != std::string::npos);
    CHECK(composed.text.find("987654") != std::string::npos);
    CHECK(composed.text.find("1,234,567") == std::string::npos);
  }
}
#endif

TEST_CASE("T10-MSG-6: composed status fits well within 4096 bytes") {
  tessera_context_v1 ctx{};
  ctx.code = (std::numeric_limits<std::int32_t>::min)();
  ctx.phase = (std::numeric_limits<std::uint32_t>::max)();
  ctx.os_code = (std::numeric_limits<std::int32_t>::min)();
  ctx.flags = TESSERA_CONTEXT_CONTROL_CANCELLED;
  ctx.transaction = (std::numeric_limits<std::uint64_t>::max)();
  ctx.cancel_reason = (std::numeric_limits<std::uint32_t>::max)();

  for (std::size_t i = 0; i < kLanguageCount; ++i) {
    const auto lang = static_cast<Language>(i);
    const auto composed = compose_status(ctx, lang);
    CHECK(composed.text.size() <= 4096);
    for (const auto &entry : catalog()) {
      CHECK(entry.text.value[i].size() <= 4096);
    }
  }
}

TEST_CASE("T10-MSG-2: CLI English status labels match API labels") {
  for (const auto &api_entry : tessera::api::status_labels()) {
    const auto id = status_message_id(api_entry.code);
    REQUIRE(id.has_value());
    CHECK(message_text(*id, Language::en) == api_entry.label);
  }
  CHECK(message_text(MessageId::status_unknown, Language::en) ==
        tessera::api::status_label(12345));

  tessera_context_v1 ctx{};
  ctx.code = TESSERA_CONTROL_PENDING;
  ctx.phase = TESSERA_PHASE_STEP;
  ctx.os_code = 7;
  ctx.flags = TESSERA_CONTEXT_CONTROL_CANCELLED;
  ctx.transaction = 42;
  ctx.cancel_reason = 2;
  CHECK(compose_status(ctx, Language::en).text ==
        tessera::api::format_status(ctx));
}
