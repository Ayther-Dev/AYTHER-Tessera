#include <tessera/tessera.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <latch>
#include <string_view>
#include <thread>
#include <vector>

namespace {

template <class T> T initialized() {
  T value{};
  value.header = {sizeof(T), TESSERA_ABI_MAJOR, 0};
  return value;
}

} // namespace

int main() {
  constexpr int kThreads = 16;
  constexpr std::string_view kBackend = "synthetic.complete";
  std::array<std::uint8_t, 16> mem{};
  for (std::size_t j = 0; j < mem.size(); ++j)
    mem[j] = static_cast<std::uint8_t>((3 + 17 * j) % 256);

  std::latch start_gate(kThreads);
  std::array<std::vector<std::uint8_t>, kThreads> results;
  std::array<tessera_status, kThreads> statuses{};
  std::vector<std::thread> threads;
  threads.reserve(kThreads);

  for (int i = 0; i < kThreads; ++i) {
    threads.emplace_back([&, i] {
      auto info = initialized<tessera_session_config_info_v1>();
      info.backend_id = {
          reinterpret_cast<const std::uint8_t *>(kBackend.data()),
          kBackend.size()};
      info.initial_persistent_memory = {mem.data(), mem.size()};
      auto ctx = initialized<tessera_context_v1>();
      std::uint64_t required = 0;
      start_gate.arrive_and_wait();
      if (tessera_session_config_build_v1(&info, {nullptr, 0}, &required,
                                          &ctx) != TESSERA_BUFFER_TOO_SMALL) {
        statuses[i] = TESSERA_BACKEND_FAILURE;
        return;
      }
      results[i].resize(required);
      statuses[i] = tessera_session_config_build_v1(
          &info, {results[i].data(), results[i].size()}, &required, &ctx);
    });
  }
  for (auto &t : threads)
    t.join();

  for (int i = 0; i < kThreads; ++i) {
    if (statuses[i] != TESSERA_OK || results[i].empty() ||
        results[i] != results[0]) {
      std::fprintf(stderr, "Thread %d failed or diverged (status=%d)\n", i,
                   statuses[i]);
      return 1;
    }
  }
  return 0;
}
