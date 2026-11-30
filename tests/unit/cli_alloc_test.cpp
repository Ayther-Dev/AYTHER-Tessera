#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "messages/compose.hpp"
#include "messages/languages.hpp"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

#if !defined(TESSERA_DISABLE_NEW_OVERRIDE)
namespace {

std::atomic<std::size_t> g_alloc_count{0};

} // namespace

void *operator new(std::size_t size) {
  g_alloc_count.fetch_add(1, std::memory_order_relaxed);
  void *ptr = std::malloc(size == 0 ? 1 : size);
  if (!ptr)
    throw std::bad_alloc();
  return ptr;
}

void *operator new[](std::size_t size) { return ::operator new(size); }

void operator delete(void *ptr) noexcept { std::free(ptr); }
void operator delete(void *ptr, std::size_t) noexcept { std::free(ptr); }
void operator delete[](void *ptr) noexcept { std::free(ptr); }
void operator delete[](void *ptr, std::size_t) noexcept { std::free(ptr); }
#endif

TEST_CASE("T10-MSG-5: out_of_memory_text does not allocate memory") {
  using namespace tessera::cli::messages;
  for (std::size_t i = 0; i < kLanguageCount; ++i) {
    const auto lang = static_cast<Language>(i);
#if !defined(TESSERA_DISABLE_NEW_OVERRIDE)
    const auto before = g_alloc_count.load(std::memory_order_relaxed);
    const auto text = out_of_memory_text(lang);
    const auto after = g_alloc_count.load(std::memory_order_relaxed);
    CHECK(after == before);
#else
    const auto text = out_of_memory_text(lang);
#endif
    CHECK_FALSE(text.empty());
  }
}
