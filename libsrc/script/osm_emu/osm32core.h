// The decoded code of an OSM module and the loop that runs it.
//
// cCpu::Step reads and decodes an instruction each time it runs, which costs
// about 1,000 cycles on the PS3. Scripts run the same few thousand
// instructions over and over, so this core decodes them once, into operations
// of 16 bytes, and keeps the guest's registers in registers of the host.
// Everything rare is left to cCpu::Step, which also remains the reference:
// see Check.

#ifndef __OSM32CORE_H
#define __OSM32CORE_H

#include <osm_emu/osm32cpu.h>

#include <cstdint>
#include <string>
#include <vector>

// Needs the address of a label, which only GNU C knows.
#ifdef __GNUC__
#define OSM32_CORE
#endif

namespace osm32
{

#ifdef OSM32_CORE

class cCore
{
public:
   cCore();

   // Forgets all decoded code.
   void Reset();

   cCpu::eRunResult Run(cCpu *cpu, uint32_t stopAddress,
                        uint64_t instructionLimit, std::string *error);

   // 0: only cCpu::Step, 1: this core (the default), 2: this core, and each
   // instruction is compared with cCpu::Step
   static int m_mode;

   struct sStatistics
   {
      uint32_t instructions; // decoded ones
      uint32_t operations;   // made from them
      uint32_t steps;        // instructions left to cCpu::Step
      uint32_t checked;      // instructions compared in mode 2
      uint32_t different;    // and those with another result
   };
   static sStatistics m_statistics;

private:
   struct sOp
   {
      uint32_t handler;
      uint32_t a;
      uint32_t b;
      uint32_t target;
   };
   struct sEntry
   {
      uint32_t eip; // 0: free
      uint32_t index;
   };
   struct sLink
   {
      uint32_t index;
      uint32_t eip;
   };
   struct sParsed;

   static const void *const *m_labels;

   static cCpu::eRunResult Execute(cCore *core, cCpu *cpu,
                                   uint32_t stopAddress,
                                   uint64_t instructionLimit,
                                   std::string *error);

   const sOp *Find(cCpu *cpu, uint32_t eip);
   const sOp *Resolve(cCpu *cpu, uint32_t source, uint32_t eip);
   uint32_t Lookup(uint32_t eip) const;
   void Register(uint32_t eip, uint32_t index);
   bool Decode(const uint8_t *code, uint32_t base, uint32_t size,
               uint32_t eip);
   uint32_t Emit(unsigned handler, uint32_t a = 0, uint32_t b = 0);
   void EmitPlace(const sParsed &in, unsigned *column, uint32_t *displacement);
   void Point(uint32_t index, uint32_t to);

   void Check(cCpu *cpu, unsigned instructions, bool carryKnown);
   void Compare(cCpu *cpu, bool carryKnown);

   std::vector<sOp> m_ops;       // never grows, operations point to each other
   std::vector<uint32_t> m_eips; // the instruction each of them belongs to
   uint32_t m_count;
   uint32_t m_eip;
   bool m_full;
   int m_depth;
   std::vector<sEntry> m_entries; // where the decoded instructions are
   uint32_t m_entryCount;
   std::vector<sLink> m_links;

   // mode 2
   bool m_checking;
   bool m_pending;
   uint32_t m_checkEip;
   sCpuState m_expected;
   cMemory::tLog m_writes;
};

#endif // OSM32_CORE

} // namespace osm32

#endif // __OSM32CORE_H
