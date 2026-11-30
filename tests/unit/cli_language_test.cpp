#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "messages/language.hpp"

#include <array>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::cli::messages;

EnvResult make_env(EnvStatus status, std::wstring_view val = {}) {
  EnvResult r{};
  r.status = status;
  if (status == EnvStatus::value) {
    r.length = val.size();
    for (std::size_t i = 0; i < val.size() && i < r.buffer.size(); ++i)
      r.buffer[i] = val[i];
  }
  return r;
}

LanguageResolution run_resolve(std::initializer_list<const wchar_t *> args,
                               const EnvReader &env) {
  std::vector<const wchar_t *> vec(args);
  return resolve_language(static_cast<int>(vec.size()), vec.data(), env);
}

} // namespace

TEST_CASE("T10-LANG-1: environment, precedence and validation") {
  SUBCASE("No --lang and absent env defaults to en") {
    const auto r = run_resolve({L"tessera"}, [](std::wstring_view) {
      return make_env(EnvStatus::absent);
    });
    CHECK(r.language == Language::en);
    CHECK_FALSE(r.error.has_value());
  }

  SUBCASE("Env es selects es") {
    const auto r = run_resolve({L"tessera"}, [](std::wstring_view) {
      return make_env(EnvStatus::value, L"es");
    });
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
  }

  SUBCASE("Empty env defaults to en without error") {
    const auto r = run_resolve({L"tessera"}, [](std::wstring_view) {
      return make_env(EnvStatus::empty);
    });
    CHECK(r.language == Language::en);
    CHECK_FALSE(r.error.has_value());
  }

  SUBCASE("Invalid env values produce cli.lang.invalid_env with en") {
    const std::array invalid_vals{L" es", L"es\n",  L"EN", L"es-AR",
                                  L"C",   L"POSIX", L"pt"};
    for (const auto *val : invalid_vals) {
      INFO("Testing env value");
      const auto r = run_resolve({L"tessera"}, [val](std::wstring_view) {
        return make_env(EnvStatus::value, val);
      });
      CHECK(r.language == Language::en);
      CHECK(r.error == MessageId::lang_invalid_env);
    }

    const auto r_long = run_resolve({L"tessera"}, [](std::wstring_view) {
      return make_env(EnvStatus::too_long);
    });
    CHECK(r_long.language == Language::en);
    CHECK(r_long.error == MessageId::lang_invalid_env);
  }

  SUBCASE("--lang es overrides env en") {
    const auto r =
        run_resolve({L"tessera", L"--lang", L"es"}, [](std::wstring_view) {
          return make_env(EnvStatus::value, L"en");
        });
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
  }

  SUBCASE("--lang es with invalid env fr does not call env") {
    bool called = false;
    const auto r =
        run_resolve({L"tessera", L"--lang", L"es"}, [&](std::wstring_view) {
          called = true;
          return make_env(EnvStatus::value, L"fr");
        });
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
    CHECK_FALSE(called);
  }
}

TEST_CASE("T10-LANG-1: --lang errors and error language selection") {
  SUBCASE("--lang fr without env -> en") {
    const auto r =
        run_resolve({L"tessera", L"--lang", L"fr"}, [](std::wstring_view) {
          return make_env(EnvStatus::absent);
        });
    CHECK(r.error == MessageId::lang_invalid_value);
    CHECK(r.language == Language::en);
  }

  SUBCASE("--lang fr with env es -> es") {
    const auto r =
        run_resolve({L"tessera", L"--lang", L"fr"}, [](std::wstring_view) {
          return make_env(EnvStatus::value, L"es");
        });
    CHECK(r.error == MessageId::lang_invalid_value);
    CHECK(r.language == Language::es);
  }

  SUBCASE("--lang invalid variants") {
    static constexpr wchar_t kInvalidUtf16[] = {0xD800, 0};
    const std::array bad_vals{L"EN", L"es-AR", L"en_US.UTF-8", L"pt",
                              kInvalidUtf16};
    for (const auto *val : bad_vals) {
      const auto r =
          run_resolve({L"tessera", L"--lang", val}, [](std::wstring_view) {
            return make_env(EnvStatus::absent);
          });
      CHECK(r.error == MessageId::lang_invalid_value);
      CHECK(r.language == Language::en);
    }
  }

  SUBCASE("--lang as last token -> missing_value") {
    const auto r = run_resolve({L"tessera", L"--lang"}, [](std::wstring_view) {
      return make_env(EnvStatus::value, L"es");
    });
    CHECK(r.error == MessageId::lang_missing_value);
    CHECK(r.language == Language::es);
  }

  SUBCASE("--lang --backend x -> invalid_value") {
    const auto r = run_resolve(
        {L"tessera", L"--lang", L"--backend", L"x"},
        [](std::wstring_view) { return make_env(EnvStatus::absent); });
    CHECK(r.error == MessageId::lang_invalid_value);
    CHECK(r.language == Language::en);
  }

  SUBCASE("--lang es --lang en -> repeated, first valid es") {
    const auto r = run_resolve(
        {L"tessera", L"--lang", L"es", L"--lang", L"en"},
        [](std::wstring_view) { return make_env(EnvStatus::absent); });
    CHECK(r.error == MessageId::lang_repeated);
    CHECK(r.language == Language::es);
  }

  SUBCASE("--lang es --lang es -> repeated, es") {
    const auto r = run_resolve(
        {L"tessera", L"--lang", L"es", L"--lang", L"es"},
        [](std::wstring_view) { return make_env(EnvStatus::absent); });
    CHECK(r.error == MessageId::lang_repeated);
    CHECK(r.language == Language::es);
  }

  SUBCASE("--lang --lang -> invalid_value") {
    const auto r =
        run_resolve({L"tessera", L"--lang", L"--lang"}, [](std::wstring_view) {
          return make_env(EnvStatus::absent);
        });
    CHECK(r.error == MessageId::lang_invalid_value);
    CHECK(r.language == Language::en);
  }

  SUBCASE("--lang fr --lang -> missing_value priority") {
    const auto r = run_resolve(
        {L"tessera", L"--lang", L"fr", L"--lang"},
        [](std::wstring_view) { return make_env(EnvStatus::absent); });
    CHECK(r.error == MessageId::lang_missing_value);
    CHECK(r.language == Language::en);
  }
}

TEST_CASE("T10-LANG-2: --lang positions and non-matching tokens") {
  const auto absent = [](std::wstring_view) {
    return make_env(EnvStatus::absent);
  };

  SUBCASE("Before command") {
    const auto r = run_resolve(
        {L"tessera", L"--lang", L"es", L"backend", L"list"}, absent);
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
    REQUIRE(r.remaining.size() == 3);
    CHECK(std::wstring_view(r.remaining[0]) == L"tessera");
    CHECK(std::wstring_view(r.remaining[1]) == L"backend");
    CHECK(std::wstring_view(r.remaining[2]) == L"list");
  }

  SUBCASE("Between backend and list") {
    const auto r = run_resolve(
        {L"tessera", L"backend", L"--lang", L"es", L"list"}, absent);
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
    REQUIRE(r.remaining.size() == 3);
    CHECK(std::wstring_view(r.remaining[1]) == L"backend");
    CHECK(std::wstring_view(r.remaining[2]) == L"list");
  }

  SUBCASE("At the end") {
    const auto r = run_resolve(
        {L"tessera", L"backend", L"list", L"--lang", L"es"}, absent);
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
    REQUIRE(r.remaining.size() == 3);
    CHECK(std::wstring_view(r.remaining[1]) == L"backend");
    CHECK(std::wstring_view(r.remaining[2]) == L"list");
  }

  SUBCASE("Between detect options") {
    const auto r = run_resolve({L"tessera", L"detect", L"--lang", L"es",
                                L"rom.md", L"--report", L"out.json"},
                               absent);
    CHECK(r.language == Language::es);
    CHECK_FALSE(r.error.has_value());
    REQUIRE(r.remaining.size() == 5);
    CHECK(std::wstring_view(r.remaining[1]) == L"detect");
    CHECK(std::wstring_view(r.remaining[2]) == L"rom.md");
    CHECK(std::wstring_view(r.remaining[3]) == L"--report");
    CHECK(std::wstring_view(r.remaining[4]) == L"out.json");
  }

  SUBCASE("--lang=es and --LANG es remain untouched") {
    const auto r = run_resolve(
        {L"tessera", L"--lang=es", L"--LANG", L"es", L"backend", L"list"},
        absent);
    CHECK(r.language == Language::en);
    CHECK_FALSE(r.error.has_value());
    REQUIRE(r.remaining.size() == 6);
    CHECK(std::wstring_view(r.remaining[1]) == L"--lang=es");
    CHECK(std::wstring_view(r.remaining[2]) == L"--LANG");
    CHECK(std::wstring_view(r.remaining[3]) == L"es");
  }
}
