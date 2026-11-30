#include "mcd/mcd_backend.hpp"

#include "domain/result.hpp"
#include "mcd/bios.hpp"
#include "mcd/disc_image.hpp"
#include "mcd/mcd_system.hpp"
#include "tessera/tessera.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

namespace tessera::mcd {
namespace {

class McdBackend final : public IEmulatedSystem {
public:
  McdBackend(std::vector<std::uint8_t> bios, DiscImage disc,
             md::MachineConfig cfg, std::span<const std::uint8_t> initial_buram)
      : sys_(std::move(bios), std::move(disc), cfg, initial_buram) {
    refresh_buffers();
  }

  std::string_view backend_id() const noexcept override { return "megacd"; }
  std::uint32_t system() const noexcept override {
    return TESSERA_SYSTEM_MEGA_CD;
  }
  std::uint64_t capabilities() const noexcept override { return 0x20FU; }
  InputLayout input_layout() const noexcept override {
    return kPadsInputLayout;
  }

  void step(const InputState &input) override {
    inputs_ = input;
    auto encode_pad = [&](std::size_t base) {
      std::uint16_t mask = 0;
      for (std::size_t b = 0; b < 12; ++b) {
        if (input[base + b] != 0) {
          mask |= static_cast<std::uint16_t>(1U << b);
        }
      }
      return mask;
    };
    sys_.set_pad(0, encode_pad(0));
    sys_.set_pad(1, encode_pad(kPadControls));
    sys_.run_frame();
    refresh_buffers();
  }

  std::uint64_t frame() const noexcept override { return sys_.frame(); }
  std::uint64_t tick() const noexcept override { return sys_.logical_tick(); }
  std::uint64_t frame_ticks() const noexcept override {
    return sys_.frame_ticks();
  }
  std::uint64_t tick_hz() const noexcept override { return sys_.tick_hz(); }
  const InputState &latched_inputs() const noexcept override { return inputs_; }

  std::uint32_t frame_width() const noexcept override { return sys_.width(); }
  std::uint32_t frame_height() const noexcept override { return sys_.height(); }
  const Bytes &pixels() const noexcept override { return pixels_; }
  const Bytes &pcm() const noexcept override { return pcm_; }
  bool original_available() const noexcept override {
    return sys_.frame() != 0 && !pixels_.empty();
  }

  Bytes machine_record() const override { return sys_.save_state(); }

  void restore_record(std::span<const std::uint8_t> record,
                      std::uint64_t /*frame*/,
                      const InputState &inputs) override {
    require(sys_.restore_state(record), TESSERA_CHECKPOINT_INVALID,
            TESSERA_PHASE_RESTORE);
    inputs_ = inputs;
    refresh_buffers();
  }

  std::vector<RegionData> regions(std::uint64_t mask) const override {
    std::vector<RegionData> out;
    if ((mask & TESSERA_REGION_MEMORY) != 0U) {
      const auto ram = sys_.md_system().work_ram();
      RegionData d{};
      d.kind = TESSERA_REGION_MEMORY;
      d.encoding = TESSERA_ENCODING_U32;
      d.address = 0xFF0000;
      d.element_bytes = 1;
      d.element_count = static_cast<std::uint32_t>(ram.size());
      d.data.assign(ram.begin(), ram.end());
      out.push_back(std::move(d));
    }
    return out;
  }

private:
  void refresh_buffers() {
    const auto &px = sys_.frame_pixels();
    pixels_.resize(px.size() * 4U);
    if (!px.empty()) {
      std::memcpy(pixels_.data(), px.data(), pixels_.size());
    }
    const auto aud = sys_.audio();
    pcm_.resize(aud.size() * 2U);
    if (!aud.empty()) {
      std::memcpy(pcm_.data(), aud.data(), pcm_.size());
    }
  }

  McdSystem sys_;
  InputState inputs_{};
  Bytes pixels_;
  Bytes pcm_;
};

} // namespace

std::unique_ptr<IEmulatedSystem>
make_backend(std::string_view /*id*/, wire::View content, wire::View memory) {
  std::vector<std::uint8_t> bios_bytes;
  std::span<const std::uint8_t> initial_buram;

  if (memory.size() >= kBiosSizeBytes) {
    bios_bytes.assign(memory.begin(), memory.begin() + kBiosSizeBytes);
    if (memory.size() > kBiosSizeBytes) {
      initial_buram = memory.subspan(kBiosSizeBytes);
    }
  } else {
    if (!memory.empty()) {
      const auto v = validate_bios(memory);
      throw Failure{v.error_code == "bios.missing" ? TESSERA_BIOS_MISSING
                                                   : TESSERA_BIOS_INVALID,
                    TESSERA_PHASE_CREATE};
    }
    std::filesystem::path p;
#ifdef _WIN32
    char *env_path = nullptr;
    std::size_t env_len = 0;
    if (_dupenv_s(&env_path, &env_len, "AYTHER_MCD_BIOS_PATH") != 0 ||
        !env_path || *env_path == '\0') {
      if (env_path) {
        std::free(env_path);
      }
      throw Failure{TESSERA_BIOS_MISSING, TESSERA_PHASE_CREATE};
    }
    p = env_path;
    std::free(env_path);
#else
    const char *env_path = std::getenv("AYTHER_MCD_BIOS_PATH");
    if (!env_path || *env_path == '\0') {
      throw Failure{TESSERA_BIOS_MISSING, TESSERA_PHASE_CREATE};
    }
    p = env_path;
#endif
    const auto v = load_bios_file(p, bios_bytes);
    if (!v.ok) {
      throw Failure{v.error_code == "bios.missing" ? TESSERA_BIOS_MISSING
                                                   : TESSERA_BIOS_INVALID,
                    TESSERA_PHASE_CREATE};
    }
  }

  const auto v = validate_bios(bios_bytes);
  if (!v.ok) {
    throw Failure{v.error_code == "bios.missing" ? TESSERA_BIOS_MISSING
                                                 : TESSERA_BIOS_INVALID,
                  TESSERA_PHASE_CREATE};
  }

  DiscImage disc;
  const auto disc_res = disc.load_from_bytes(content);
  require(disc_res.ok, TESSERA_INVALID_CONTENT, TESSERA_PHASE_CREATE);

  const md::Region region = (v.region == BiosRegion::Japan) ? md::Region::japan
                            : (v.region == BiosRegion::Europe)
                                ? md::Region::europe
                                : md::Region::usa;
  return std::make_unique<McdBackend>(std::move(bios_bytes), std::move(disc),
                                      md::MachineConfig::for_region(region),
                                      initial_buram);
}

} // namespace tessera::mcd
