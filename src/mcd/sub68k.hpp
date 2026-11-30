#pragma once

#include "mcd/gate_array.hpp"
#include "md/state_io.hpp"

#include "Moira.h"

namespace tessera::mcd {

class Sub68k final : public moira::Moira {
public:
  explicit Sub68k(GateArray &ga);

  void set_ipl_sampled(moira::u8 level) {
    setIPL(level);
    reg.ipl = level;
  }

  /// Executes `cycles` at 12.5 MHz if Sub-CPU is not reset or bus-halted.
  /// Returns the actual cycles executed.
  int step_cycles(int cycles);

  void save(md::StateWriter &w) const;
  void load(md::StateReader &r);

protected:
  moira::u8 read8(moira::u32 addr) const override;
  moira::u16 read16(moira::u32 addr) const override;
  moira::u32 read32(moira::u32 addr) const override;
  void write8(moira::u32 addr, moira::u8 val) const override;
  void write16(moira::u32 addr, moira::u16 val) const override;
  void write32(moira::u32 addr, moira::u32 val) const override;

private:
  GateArray &ga_;
  bool prev_reset_{true};
};

} // namespace tessera::mcd
