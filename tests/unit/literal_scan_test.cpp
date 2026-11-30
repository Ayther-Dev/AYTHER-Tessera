#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct Finding {
  std::string path;
  std::size_t line{};
  std::string detail;
};

struct AllowEntry {
  std::string path;
  std::string literal;
  bool operator<(const AllowEntry &other) const {
    return std::tie(path, literal) < std::tie(other.path, other.literal);
  }
};

constexpr std::array<std::string_view, 14> kForbiddenSystemApis{{
    "GetUserDefaultUILanguage",
    "GetUserDefaultLangID",
    "GetUserDefaultLCID",
    "GetUserDefaultLocaleName",
    "GetSystemDefaultUILanguage",
    "GetSystemDefaultLangID",
    "GetSystemDefaultLCID",
    "GetSystemDefaultLocaleName",
    "GetUserPreferredUILanguages",
    "GetThreadPreferredUILanguages",
    "GetThreadUILanguage",
    "GetThreadLocale",
    "setlocale",
    "_wsetlocale",
}};

bool is_ident_start(unsigned char ch) {
  return std::isalpha(ch) != 0 || ch == '_';
}

bool is_ident_cont(unsigned char ch) {
  return std::isalnum(ch) != 0 || ch == '_';
}

bool is_suspicious_literal(std::string_view literal) {
  if (!literal.empty() && literal.back() == '.')
    return true;
  for (const unsigned char ch : literal) {
    if (ch == ' ' || ch >= 0x80)
      return true;
  }
  return false;
}

bool is_forbidden_api(std::string_view ident) {
  return std::find(kForbiddenSystemApis.begin(), kForbiddenSystemApis.end(),
                   ident) != kForbiddenSystemApis.end();
}

std::vector<Finding> scan_source(std::string_view rel_path,
                                 std::string_view content,
                                 const std::set<AllowEntry> &allowlist,
                                 bool check_forbidden_apis) {
  std::vector<Finding> findings;
  std::size_t i = 0;
  std::size_t line = 1;
  const std::size_t n = content.size();

  auto advance = [&](std::size_t count = 1) {
    for (std::size_t k = 0; k < count && i < n; ++k, ++i) {
      if (content[i] == '\n')
        ++line;
    }
  };

  auto check_literal = [&](std::size_t start_line, std::string_view lit) {
    if (is_suspicious_literal(lit) &&
        !allowlist.contains({std::string(rel_path), std::string(lit)})) {
      findings.push_back({std::string(rel_path), start_line,
                          "suspicious literal: \"" + std::string(lit) + "\""});
    }
  };

  while (i < n) {
    const char ch = content[i];

    // Line comment
    if (ch == '/' && i + 1 < n && content[i + 1] == '/') {
      advance(2);
      while (i < n && content[i] != '\n')
        advance();
      continue;
    }

    // Block comment
    if (ch == '/' && i + 1 < n && content[i + 1] == '*') {
      advance(2);
      while (i + 1 < n && !(content[i] == '*' && content[i + 1] == '/'))
        advance();
      if (i + 1 < n)
        advance(2);
      else
        advance(n - i);
      continue;
    }

    // Check encoding prefix before string/char literal
    std::size_t prefix_len = 0;
    if (content.substr(i).starts_with("u8"))
      prefix_len = 2;
    else if (ch == 'L' || ch == 'u' || ch == 'U')
      prefix_len = 1;

    // Raw string literal: [u8|L|u|U]R"delim(...)delim"
    if (i + prefix_len + 1 < n && content[i + prefix_len] == 'R' &&
        content[i + prefix_len + 1] == '"') {
      const std::size_t start_line = line;
      advance(prefix_len + 2);
      const std::size_t delim_start = i;
      while (i < n && content[i] != '(')
        advance();
      const std::string_view delim =
          content.substr(delim_start, i - delim_start);
      if (i < n)
        advance(); // '('
      const std::size_t body_start = i;
      std::string closing = ")";
      closing.append(delim);
      closing.push_back('"');
      while (i < n && !content.substr(i).starts_with(closing))
        advance();
      const std::string_view body = content.substr(body_start, i - body_start);
      if (i < n)
        advance(closing.size());
      check_literal(start_line, body);
      continue;
    }

    // Regular string literal: [u8|L|u|U]"..."
    if (i + prefix_len < n && content[i + prefix_len] == '"') {
      const std::size_t start_line = line;
      advance(prefix_len + 1);
      const std::size_t body_start = i;
      while (i < n && content[i] != '"') {
        if (content[i] == '\\' && i + 1 < n)
          advance(2);
        else
          advance();
      }
      const std::string_view body = content.substr(body_start, i - body_start);
      if (i < n)
        advance(); // '"'
      check_literal(start_line, body);
      continue;
    }

    // Character literal: [u8|L|u|U]'...'
    if (i + prefix_len < n && content[i + prefix_len] == '\'') {
      advance(prefix_len + 1);
      while (i < n && content[i] != '\'') {
        if (content[i] == '\\' && i + 1 < n)
          advance(2);
        else
          advance();
      }
      if (i < n)
        advance();
      continue;
    }

    // Identifier
    if (is_ident_start(static_cast<unsigned char>(ch))) {
      const std::size_t ident_line = line;
      const std::size_t ident_start = i;
      while (i < n && is_ident_cont(static_cast<unsigned char>(content[i])))
        advance();
      if (check_forbidden_apis) {
        const std::string_view ident =
            content.substr(ident_start, i - ident_start);
        if (is_forbidden_api(ident)) {
          findings.push_back({std::string(rel_path), ident_line,
                              "forbidden system API: " + std::string(ident)});
        }
      }
      continue;
    }

    advance();
  }

  return findings;
}

std::set<AllowEntry> load_allowlist(const std::filesystem::path &path) {
  std::ifstream input(path);
  REQUIRE(input.is_open());
  std::set<AllowEntry> entries;
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    const auto tab1 = line.find('\t');
    REQUIRE(tab1 != std::string::npos);
    const auto tab2 = line.find('\t', tab1 + 1);
    REQUIRE(tab2 != std::string::npos);
    entries.insert(
        {line.substr(0, tab1), line.substr(tab1 + 1, tab2 - tab1 - 1)});
  }
  return entries;
}

std::string read_text(const std::filesystem::path &path) {
  std::ifstream input(path, std::ios::binary);
  REQUIRE(input.is_open());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("T10-LIT-1: lexer self-tests") {
  const std::set<AllowEntry> empty_allow;

  CHECK(scan_source("t.cpp", "// \"comment with spaces.\"\n", empty_allow, true)
            .empty());
  CHECK(scan_source("t.cpp",
                    "/* \"block comment.\" GetUserDefaultUILanguage */",
                    empty_allow, true)
            .empty());
  CHECK(scan_source("t.cpp", "char c = ' '; wchar_t w = L'\\x00f3';",
                    empty_allow, true)
            .empty());
  CHECK(scan_source("t.cpp", R"(const char* s = "escaped \"quote\"";)",
                    empty_allow, true)
            .size() == 1);
  CHECK(scan_source("t.cpp", "const char* s = u8\"á\";", empty_allow, true)
            .size() == 1);
  CHECK(scan_source("t.cpp", "const wchar_t* s = L\"hello world\";",
                    empty_allow, true)
            .size() == 1);
  CHECK(scan_source("t.cpp", "const char* s = R\"delim(hello world)delim\";",
                    empty_allow, true)
            .size() == 1);
  CHECK(scan_source("t.cpp", "const char* s = \"a \" \"b\";", empty_allow, true)
            .size() == 1);
  CHECK(scan_source("t.cpp", "auto x = GetUserDefaultUILanguage();",
                    empty_allow, true)
            .size() == 1);
  CHECK(scan_source("t.cpp", "const char* ok = \"backend\";", empty_allow, true)
            .empty());
}

TEST_CASE("T10-LIT-1: src/cli and src/api have no unallowed literals or system "
          "language APIs") {
  const std::filesystem::path root(TESSERA_SOURCE_DIR);
  const auto allowlist =
      load_allowlist(root / "tests/support/literal_allowlist.txt");

  std::vector<Finding> all_findings;
  for (const auto *subdir : {"src/cli", "src/api"}) {
    const auto dir = root / subdir;
    const bool is_cli = std::string_view(subdir) == "src/cli";
    for (const auto &entry :
         std::filesystem::recursive_directory_iterator(dir)) {
      if (!entry.is_regular_file())
        continue;
      const auto ext = entry.path().extension().string();
      if (ext != ".cpp" && ext != ".hpp")
        continue;
      auto rel = std::filesystem::relative(entry.path(), root).generic_string();
      if (rel == "src/cli/messages/catalog.cpp" ||
          rel == "src/api/status_labels.cpp")
        continue;
      const auto text = read_text(entry.path());
      auto findings = scan_source(rel, text, allowlist, is_cli);
      all_findings.insert(all_findings.end(), findings.begin(), findings.end());
    }
  }

  for (const auto &f : all_findings) {
    MESSAGE(f.path << ":" << f.line << " -> " << f.detail);
  }
  CHECK(all_findings.empty());
}
