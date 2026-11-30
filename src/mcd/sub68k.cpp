#include "mcd/sub68k.hpp"

namespace tessera::mcd {

Sub68k::Sub68k(GateArray &ga) : ga_(ga) { setModel(moira::Model::M68000); }

int Sub68k::step_cycles(int cycles) {
  const bool in_reset = ga_.sub_reset_asserted();
  if (prev_reset_ && !in_reset) {
    reset();
  }
  prev_reset_ = in_reset;

  if (ga_.sub_halted() || cycles <= 0) {
    return 0;
  }

  int total_elapsed = 0;
  constexpr int kQuantum = 64;
  while (total_elapsed < cycles && !ga_.sub_halted()) {
    set_ipl_sampled(ga_.pending_sub_ipl());
    const int chunk = std::min(kQuantum, cycles - total_elapsed);
    const moira::i64 before = clock;
    execute(chunk);
    const int elapsed = static_cast<int>(clock - before);
    if (elapsed <= 0) {
      break;
    }
    ga_.tick_sub_cycles(static_cast<std::uint32_t>(elapsed));
    total_elapsed += elapsed;
  }
  return total_elapsed;
}

moira::u8 Sub68k::read8(moira::u32 addr) const { return ga_.sub_read8(addr); }
moira::u16 Sub68k::read16(moira::u32 addr) const {
  return ga_.sub_read16(addr);
}
moira::u32 Sub68k::read32(moira::u32 addr) const {
  return (static_cast<moira::u32>(ga_.sub_read16(addr)) << 16) |
         ga_.sub_read16(addr + 2);
}

void Sub68k::write8(moira::u32 addr, moira::u8 val) const {
  ga_.sub_write8(addr, val);
}
void Sub68k::write16(moira::u32 addr, moira::u16 val) const {
  ga_.sub_write16(addr, val);
}
void Sub68k::write32(moira::u32 addr, moira::u32 val) const {
  ga_.sub_write16(addr, static_cast<moira::u16>(val >> 16));
  ga_.sub_write16(addr + 2, static_cast<moira::u16>(val & 0xFFFFU));
}

void Sub68k::save(md::StateWriter &w) const {
  w.boolean(prev_reset_);
  w.i64(clock);
  w.u32(reg.pc);
  w.u32(reg.pc0);
  const auto &sr = reg.sr;
  for (const bool flag :
       {sr.t1, sr.t0, sr.s, sr.m, sr.x, sr.n, sr.z, sr.v, sr.c})
    w.boolean(flag);
  w.u8(sr.ipl);
  for (const auto v : reg.r)
    w.u32(v);
  w.u32(reg.usp);
  w.u32(reg.isp);
  w.u32(reg.msp);
  w.u8(reg.ipl);
  w.u32(reg.vbr);
  w.u32(reg.sfc);
  w.u32(reg.dfc);
  w.u32(reg.cacr);
  w.u32(reg.caar);
  w.u16(queue.irc);
  w.u16(queue.ird);
  w.u8(static_cast<std::uint8_t>(irqMode));
  w.u8(ipl);
  w.u8(fcl);
  w.u8(fcSource);
  w.i32(exception);
  w.i32(loopModeDelay);
  w.u16(readBuffer);
  w.u16(writeBuffer);
  w.i32(flags);
}

void Sub68k::load(md::StateReader &r) {
  prev_reset_ = r.boolean();
  clock = r.i64();
  reg.pc = r.u32();
  reg.pc0 = r.u32();
  auto &sr = reg.sr;
  for (bool *flag :
       {&sr.t1, &sr.t0, &sr.s, &sr.m, &sr.x, &sr.n, &sr.z, &sr.v, &sr.c})
    *flag = r.boolean();
  sr.ipl = r.u8();
  for (auto &v : reg.r)
    v = r.u32();
  reg.usp = r.u32();
  reg.isp = r.u32();
  reg.msp = r.u32();
  reg.ipl = r.u8();
  reg.vbr = r.u32();
  reg.sfc = r.u32();
  reg.dfc = r.u32();
  reg.cacr = r.u32();
  reg.caar = r.u32();
  queue.irc = r.u16();
  queue.ird = r.u16();
  const auto mode = r.u8();
  if (mode > static_cast<std::uint8_t>(moira::IrqMode::UNINITIALIZED))
    r.fail();
  irqMode = static_cast<moira::IrqMode>(mode);
  ipl = r.u8();
  fcl = r.u8();
  fcSource = r.u8();
  exception = r.i32();
  loopModeDelay = r.i32();
  readBuffer = r.u16();
  writeBuffer = r.u16();
  flags = r.i32();
}

} // namespace tessera::mcd
