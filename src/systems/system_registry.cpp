#include "systems/system_registry.hpp"
#include "backends/synthetic/synthetic_backend.hpp"
#if TESSERA_CLOWN_REFERENCE
#include "backends/megadrive/megadrive_backend.hpp"
#endif
#ifndef TESSERA_SMS
#define TESSERA_SMS 0
#endif
#if TESSERA_MEGADRIVE
#include "mcd/mcd_backend.hpp"
#include "md/md_backend.hpp"
#endif
#if TESSERA_SMS
#include "sms/sms_backend.hpp"
#endif
#include "systems/system_detector.hpp"
namespace tessera {
std::span<const SystemRegistration> SystemRegistry::registrations() {
  constexpr std::size_t count = 2 + (TESSERA_CLOWN_REFERENCE ? 1 : 0) +
                                (TESSERA_MEGADRIVE ? 3 : 0) +
                                (TESSERA_SMS ? 3 : 0);
  static_assert(count <= kMaxRegistrations);
  static const std::array<SystemRegistration, count> entries{{
#if TESSERA_MEGADRIVE
      {"megadrive", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_MEGA_DRIVE, 0x1FFF,
       md::make_backend},
#endif
#if TESSERA_SMS
      {"mastersystem", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_MASTER_SYSTEM,
       0x1FFF, sms::make_backend},
      {"gamegear", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_GAME_GEAR, 0x1FFF,
       sms::make_backend},
      {"sg1000", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_SG1000, 0x1FFF,
       sms::make_backend},
#endif
#if TESSERA_MEGADRIVE
      {"megacd", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_MEGA_CD, 0x1FFF,
       mcd::make_backend},
      {"pico", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_PICO, 0x1FFF,
       md::make_backend},
#endif
#if TESSERA_CLOWN_REFERENCE
      {"clownmdemu", TESSERA_BACKEND_PRODUCT, TESSERA_SYSTEM_MEGA_DRIVE, 0x1FFF,
       make_megadrive_backend},
#endif
      {"synthetic.minimal", TESSERA_BACKEND_TEST, TESSERA_SYSTEM_NONE, 0x120F,
       make_synthetic_backend},
      {"synthetic.complete", TESSERA_BACKEND_TEST, TESSERA_SYSTEM_NONE, 0x1FFF,
       make_synthetic_backend}}};
  return entries;
}
const SystemRegistration *SystemRegistry::find(std::string_view id) {
  for (const auto &entry : registrations())
    if (entry.id == id)
      return &entry;
  return nullptr;
}
std::unique_ptr<IEmulatedSystem> SystemRegistry::create(std::string_view id,
                                                        wire::View content,
                                                        wire::View memory) {
  for (const auto &entry : registrations())
    if (entry.id == id)
      return entry.factory(id, content, memory);
  throw Failure{TESSERA_IMPLEMENTATION_UNAVAILABLE, TESSERA_PHASE_CREATE};
}
bool SystemRegistry::initial_reset_fault(std::string_view id,
                                         wire::View content) {
  for (const auto &entry : registrations())
    if (entry.id == id && entry.kind == TESSERA_BACKEND_TEST)
      return (parse_synthetic_content(content).flags & 1) != 0;
  return false;
}
std::string SystemRegistry::resolve(std::string_view requested,
                                    wire::View content,
                                    std::uint32_t system_override) {
  require(system_override <= TESSERA_SYSTEM_PICO);
  if (const auto *entry = find(requested)) {
    require(system_override == TESSERA_SYSTEM_NONE ||
                system_override == entry->system,
            TESSERA_INVALID_CONTENT);
    if (entry->kind == TESSERA_BACKEND_PRODUCT) {
      if (entry->system == TESSERA_SYSTEM_SG1000) {
        require(!content.empty(), TESSERA_INVALID_CONTENT);
      } else {
        const auto detection = SystemDetector::detect(content, system_override);
        require(detection.status == TESSERA_OK &&
                    detection.info.system == entry->system,
                detection.status == TESSERA_OK ? TESSERA_INVALID_CONTENT
                                               : detection.status);
      }
    }
    return std::string(entry->id);
  }
  if (requested.empty()) {
    const auto detection = SystemDetector::detect(content, system_override);
    require(detection.status == TESSERA_OK, detection.status);
    // TP-112.1 (DA-1): the native core is the default; the ClownMDEmu
    // reference backend is only ever selected by its id.
    for (const auto &entry : registrations())
      if (entry.kind == TESSERA_BACKEND_PRODUCT &&
          entry.system == detection.info.system && entry.id != "clownmdemu")
        return std::string(entry.id);
  }
  throw Failure{TESSERA_IMPLEMENTATION_UNAVAILABLE, TESSERA_PHASE_CREATE};
}
} // namespace tessera
