// Input of the native Mega Drive (spec 008, TP-108.3): two pads of twelve
// controls each, stored port-major in an InputState. The control order is the
// API's, the one of ClownMDEmu, FX-01 and the traces: up, down, left, right,
// A, B, C, start, then X, Y, Z, mode (TP-112.2). pad_mask turns it into the
// bit order of System::set_pad (B, C, A at bits 4, 5, 6).
#pragma once
#include "md/system.hpp"
#include "systems/emulated_system.hpp"

#include <cstdint>
#include <optional>

namespace tessera::md {

/// Pressed mask of `port` in `input`, or nothing when the pad is
/// contradictory: up with down, or left with right, which no pad can produce
/// (TESSERA_INPUT_CONTRADICTORY).
inline std::optional<std::uint16_t> pad_mask(const InputState &input,
                                             unsigned port) noexcept {
  static constexpr std::uint16_t kControlBits[kPadControls] = {
      kPadUp, kPadDown,  kPadLeft, kPadRight, kPadA, kPadB,
      kPadC,  kPadStart, kPadX,    kPadY,     kPadZ, kPadMode};
  const auto *c = input.data() + std::size_t{port} * kPadControls;
  if ((c[0] && c[1]) || (c[2] && c[3]))
    return std::nullopt;
  std::uint16_t mask = 0;
  for (unsigned control = 0; control < kPadControls; ++control)
    if (c[control])
      mask = static_cast<std::uint16_t>(mask | kControlBits[control]);
  return mask;
}

/// Hands both ports (and any active multitap, mouse or lightgun) to the
/// machine. False, and nothing applied, if any pad port is contradictory.
inline bool apply_input(System &system, const InputState &input) noexcept {
  const auto p0 = system.peripheral(0);
  const auto p1 = system.peripheral(1);
  const bool multitap = system.jcart().present() ||
                        p0 == PeripheralType::team_player ||
                        p1 == PeripheralType::team_player ||
                        (p0 == PeripheralType::four_way_play &&
                         p1 == PeripheralType::four_way_play);
  const bool port0_pad =
      p0 == PeripheralType::three_button || p0 == PeripheralType::six_button ||
      p0 == PeripheralType::team_player || p0 == PeripheralType::four_way_play;
  const bool port1_pad =
      p1 == PeripheralType::three_button || p1 == PeripheralType::six_button ||
      p1 == PeripheralType::team_player || p1 == PeripheralType::four_way_play;

  std::optional<std::uint16_t> first, second, third, fourth;
  if (port0_pad) {
    first = pad_mask(input, 0);
    if (!first)
      return false;
  }
  if (port1_pad) {
    second = pad_mask(input, 1);
    if (!second)
      return false;
  }
  if (multitap) {
    third = pad_mask(input, 2);
    fourth = pad_mask(input, 3);
    if (!third || !fourth)
      return false;
    system.set_pad(2, *third);
    system.set_pad(3, *fourth);
  }
  if (first)
    system.set_pad(0, *first);
  if (second)
    system.set_pad(1, *second);

  auto apply_pointer = [&](unsigned port, PeripheralType type) {
    const auto *c = input.data() + std::size_t{port} * kPadControls;
    if (type == PeripheralType::mega_mouse) {
      system.set_mouse_state(port, static_cast<std::int16_t>(c[0]),
                             static_cast<std::int16_t>(c[1]),
                             static_cast<std::uint8_t>(c[2] & 0x0F));
    } else if (type == PeripheralType::menacer ||
               type == PeripheralType::justifier) {
      system.set_lightgun_state(port, static_cast<std::int16_t>(c[0]),
                                static_cast<std::int16_t>(c[1]),
                                static_cast<std::uint8_t>(c[2] & 0x0F));
    }
  };
  apply_pointer(0, p0);
  apply_pointer(1, p1);
  return true;
}

} // namespace tessera::md
