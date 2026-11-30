#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "cli/messages/catalog.hpp"
#include "cli/messages/languages.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::string trim(std::string_view sv) {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t'))
    sv.remove_prefix(1);
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t'))
    sv.remove_suffix(1);
  return std::string(sv);
}

std::vector<std::string> split_table_row(std::string_view line) {
  std::vector<std::string> cells;
  if (line.empty() || line.front() != '|')
    return cells;
  std::size_t i = 1;
  std::string current;
  while (i < line.size()) {
    if (line[i] == '\\' && i + 1 < line.size() && line[i + 1] == '|') {
      current.push_back('|');
      i += 2;
      continue;
    }
    if (line[i] == '|') {
      cells.push_back(trim(current));
      current.clear();
      ++i;
      continue;
    }
    current.push_back(line[i]);
    ++i;
  }
  return cells;
}

} // namespace

TEST_CASE("T10-DOC-1: docs/cli.md Messages table matches catalog ids and "
          "language columns") {
  using namespace tessera::cli::messages;

  const auto doc_path =
      std::filesystem::path(TESSERA_SOURCE_DIR) / "docs/cli.md";
  std::ifstream input(doc_path);
  REQUIRE(input.is_open());

  std::vector<std::string> lines;
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    lines.push_back(std::move(line));
  }

  std::size_t idx = 0;
  while (idx < lines.size() && lines[idx] != "## Messages")
    ++idx;
  REQUIRE(idx < lines.size());
  ++idx;
  while (idx < lines.size() && lines[idx].empty())
    ++idx;
  REQUIRE(idx + 1 < lines.size());

  const auto header = split_table_row(lines[idx]);
  REQUIRE(header.size() == 1 + kLanguageCount);
  CHECK(header[0] == "message_id");
  for (std::size_t lang_idx = 0; lang_idx < kLanguageCount; ++lang_idx) {
    CHECK(header[1 + lang_idx] == kLanguages[lang_idx].tag);
  }

  // Skip separator row
  ++idx;
  const auto separator = split_table_row(lines[idx]);
  REQUIRE(separator.size() == 1 + kLanguageCount);
  ++idx;

  std::set<std::string> doc_ids;
  while (idx < lines.size() && !lines[idx].empty() && lines[idx][0] == '|') {
    const auto row = split_table_row(lines[idx]);
    REQUIRE(row.size() == 1 + kLanguageCount);
    std::string id = row[0];
    if (id.size() >= 2 && id.front() == '`' && id.back() == '`')
      id = id.substr(1, id.size() - 2);
    CHECK(doc_ids.insert(id).second);
    ++idx;
  }

  const auto cat = catalog();
  std::set<std::string> catalog_ids;
  for (const auto &entry : cat) {
    const std::string key(entry.key);
    catalog_ids.insert(key);
    INFO("Missing in docs/cli.md: " << key);
    CHECK(doc_ids.contains(key));
  }
  for (const auto &id : doc_ids) {
    INFO("Unknown id in docs/cli.md: " << id);
    CHECK(catalog_ids.contains(id));
  }
  CHECK(doc_ids.size() == cat.size());
}
