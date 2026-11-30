#include "language.hpp"

namespace tessera::cli::messages {

namespace {

std::optional<Language> match_language(std::wstring_view code) noexcept {
  for (std::size_t i = 0; i < kLanguages.size(); ++i) {
    if (kLanguages[i].code == code)
      return static_cast<Language>(i);
  }
  return std::nullopt;
}

Language language_from_env(const EnvReader &env) {
  if (!env)
    return kDefaultLanguage;
  const EnvResult res = env(L"TESSERA_LANG");
  if (res.status == EnvStatus::value) {
    if (const auto matched = match_language(res.view()))
      return *matched;
  }
  return kDefaultLanguage;
}

} // namespace

LanguageResolution resolve_language(int argc, const wchar_t *const *argv,
                                    const EnvReader &env) {
  LanguageResolution out;
  if (argc > 0 && argv != nullptr)
    out.remaining.push_back(argv[0]);

  std::vector<std::wstring_view> lang_values;
  bool missing_value = false;

  for (int i = 1; i < argc; ++i) {
    const std::wstring_view arg(argv[i]);
    if (arg == L"--lang") {
      if (i + 1 == argc) {
        missing_value = true;
      } else {
        lang_values.emplace_back(argv[i + 1]);
        ++i;
      }
    } else {
      out.remaining.push_back(argv[i]);
    }
  }

  const bool lang_given = missing_value || !lang_values.empty();
  if (!lang_given) {
    if (env) {
      const EnvResult res = env(L"TESSERA_LANG");
      if (res.status == EnvStatus::absent || res.status == EnvStatus::empty) {
        out.language = kDefaultLanguage;
      } else if (res.status == EnvStatus::value) {
        if (const auto matched = match_language(res.view())) {
          out.language = *matched;
        } else {
          out.language = kDefaultLanguage;
          out.error = MessageId::lang_invalid_env;
        }
      } else {
        out.language = kDefaultLanguage;
        out.error = MessageId::lang_invalid_env;
      }
    }
    return out;
  }

  if (!missing_value && lang_values.size() == 1) {
    if (const auto matched = match_language(lang_values[0])) {
      out.language = *matched;
      return out;
    }
  }

  if (missing_value)
    out.error = MessageId::lang_missing_value;
  else if (lang_values.size() > 1)
    out.error = MessageId::lang_repeated;
  else
    out.error = MessageId::lang_invalid_value;

  for (const auto val : lang_values) {
    if (const auto matched = match_language(val)) {
      out.language = *matched;
      return out;
    }
  }

  out.language = language_from_env(env);
  return out;
}

} // namespace tessera::cli::messages
