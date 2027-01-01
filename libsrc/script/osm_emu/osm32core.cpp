// The decoded code of an OSM module and the loop that runs it, see the header.

#include <osm_emu/osm32core.h>

#ifdef OSM32_CORE

#include <cstdio>
#include <cstring>

#ifdef DARK_PLATFORM_PS3
#include <ps3_base.h>
#define OSM32_LOG Ps3Log
#else
#define OSM32_LOG(...) fprintf(stderr, __VA_ARGS__)
#endif

namespace
{

using namespace osm32;

const uint32_t kFlagCarry = 0x00000001;
const uint32_t kFlagParity = 0x00000004;
const uint32_t kFlagAdjust = 0x00000010;
const uint32_t kFlagZero = 0x00000040;
const uint32_t kFlagSign = 0x00000080;
const uint32_t kFlagDirection = 0x00000400;
const uint32_t kFlagOverflow = 0x00000800;
const uint32_t kArithmeticFlags = kFlagCarry | kFlagParity | kFlagAdjust |
                                  kFlagZero | kFlagSign | kFlagOverflow;

// The flags are rarely needed. So an operation only notes its operands, in fl
// and fr, and what it did with them.
enum eFlags
{
   kFlagsSub,   // fl - fr; also the result of a logical operation, with fr = 0
   kFlagsSub8,  // the same for bytes, which are in the upper eight bits
   kFlagsDec,   // fl - fr with fr = 1; the carry flag is still in eflags
   kFlagsInc,   // fl - fr with fr = -1; the same
   kFlagsAdd,   // fl + fr
   kFlagsAdd8,
   kFlagsShift, // the result fl, carry and overflow in the two bits of fr
   kFlagsStored // all of them are in eflags
};

uint32_t Flags(uint32_t eflags, unsigned kind, uint32_t left, uint32_t right)
{
   if (kind == kFlagsStored)
      return eflags;

   const unsigned shift = kind == kFlagsSub8 || kind == kFlagsAdd8 ? 24 : 0;
   uint32_t flags, result;
   switch (kind)
   {
      case kFlagsAdd: case kFlagsAdd8:
         result = left + right;
         flags = (result < left ? kFlagCarry : 0) |
                 ((~(left ^ right) & (left ^ result)) >> 31 ? kFlagOverflow : 0) |
                 (((left ^ right ^ result) >> shift) & kFlagAdjust);
         break;

      case kFlagsInc:
         result = left + 1;
         flags = (eflags & kFlagCarry) |
                 (result == 0x80000000u ? kFlagOverflow : 0) |
                 ((left ^ 1 ^ result) & kFlagAdjust);
         break;

      case kFlagsShift:
         result = left;
         flags = (right & 1 ? kFlagCarry : 0) | (right & 2 ? kFlagOverflow : 0);
         break;

      default:
         result = left - right;
         flags = (kind == kFlagsDec ? eflags & kFlagCarry :
                  left < right ? kFlagCarry : 0) |
                 (((left ^ right) & (left ^ result)) >> 31 ? kFlagOverflow : 0) |
                 (((left ^ right ^ result) >> shift) & kFlagAdjust);
         break;
   }
   if (!result)
      flags |= kFlagZero;
   if (result >> 31)
      flags |= kFlagSign;
   unsigned parity = (result >> shift) & 0xff;
   parity ^= parity >> 4;
   if ((0x9669u >> (parity & 15)) & 1)
      flags |= kFlagParity;
   return (eflags & ~kArithmeticFlags) | flags;
}

bool Condition(uint32_t eflags, unsigned condition)
{
   const bool sign = (eflags & kFlagSign) != 0;
   const bool overflow = (eflags & kFlagOverflow) != 0;
   bool result;
   switch (condition >> 1)
   {
      case 0: result = overflow; break;
      case 1: result = (eflags & kFlagCarry) != 0; break;
      case 2: result = (eflags & kFlagZero) != 0; break;
      case 3: result = (eflags & (kFlagCarry | kFlagZero)) != 0; break;
      case 4: result = sign; break;
      case 5: result = (eflags & kFlagParity) != 0; break;
      case 6: result = sign != overflow; break;
      default: result = (eflags & kFlagZero) != 0 || sign != overflow; break;
   }
   return result != ((condition & 1) != 0);
}

// The conditions that fl and fr answer directly, by the code of the jump.
// -1: overflow and parity, which only Flags knows.
const int8_t kFastCondition[16] =
   { -1, -1, 0, 1, 2, 3, 4, 5, 6, 7, -1, -1, 8, 9, 10, 11 };

// add, or, and, sub, xor, cmp, test by the number in the instruction; adc and
// sbb are left to cCpu::Step.
const int8_t kAluOperation[8] = { 0, 1, -1, -1, 2, 3, 4, 5 };
enum { kAluAnd = 2, kAluCompare = 5, kAluTest = 6, kAluCount = 7 };

// The columns of operations with an address, after the eight registers.
enum { kAddressRegister = 8, kNoRegister = 9 };
// Row 8 is t, the register for everything that an instruction does in between.
enum { kTemporary = 8 };

// The operations. Those with one register have 8 entries, or 9 with t; those
// with an address have 10 columns.
enum eHandler
{
   kLoad = 0,                         // r = [address]
   kStore = kLoad + 9 * 10,           // [address] = r
   kLoadByte = kStore + 9 * 10,       // al, cl, dl, bl = [address]
   kLoadByteT = kLoadByte + 4 * 10,   // t = [address]
   kLoadHalfT = kLoadByteT + 10,
   kStoreByteT = kLoadHalfT + 10,
   kMove = kStoreByteT + 10,          // r = r; column 8: t, 9: the address
   kLea = kMove + 9 * 10,             // r = r + a
   kIndex = kLea + 8 * 8,             // address = r + r + a; row 8: no base
   kIndex4 = kIndex + 9 * 8,          // address = r + r * 4 + a
   kMoveImmediate = kIndex4 + 9 * 8,
   kZero = kMoveImmediate + 9,        // xor r, r
   kAluT = kZero + 8,                 // r op= t
   kAluToT = kAluT + kAluCount * 8,   // t op= r
   kAluImmediate = kAluToT + kAluCount * 8, // r op= b
   kAlu8T = kAluImmediate + kAluCount * 9,  // al, cl, ... op= t
   kCompare8 = kAlu8T + 6 * 8,        // t and b, bytes
   kCompareJump,                      // r and b
   kCompare8Jump = kCompareJump + 12 * 9,
   kJumpIf = kCompare8Jump + 12,
   kJumpAny = kJumpIf + 12,
   kJump,
   kJumpT,
   kCall,
   kCallT,
   kReturn,
   kLeave,
   kLeaveReturn,
   kPush,
   kPushImmediate = kPush + 9,
   kPushBSD,                          // ebx, esi, edi
   kPushSD,                           // esi, edi
   kPushBS,                           // ebx, esi
   kPop,
   kPopDSB = kPop + 8,                // edi, esi, ebx
   kPopDS,
   kPopSB,
   kFrame,                            // push ebp; mov ebp, esp
   kFrameSub,                         // push ebp; mov ebp, esp; sub esp, b
   kInc,
   kDec = kInc + 9,
   kShl = kDec + 9,
   kShr = kShl + 8,
   kSar = kShr + 8,
   kNot = kSar + 8,
   kNegate = kNot + 8,
   kByteToT = kNegate + 8,            // t = al, cl, ...
   kTToByte = kByteToT + 8,
   kSignByte = kTToByte + 8,          // r = t, sign-extended
   kSignHalf = kSignByte + 8,
   kSignEax = kSignHalf + 8,          // cdq
   kRepeat,                           // rep movs, rep stos
   kStoreFlags,
   kNop,
   kStep,                             // cCpu::Step does it
   kUnresolved,                       // a jump that was not taken before
   kCheck,                            // mode 2, before each instruction
   kHandlerCount
};

// rep movs and rep stos on whole ranges. False: cCpu::Step has to do it.
bool Repeat(cMemory &memory, sCpuState &state, uint32_t opcode)
{
   if (state.eflags & kFlagDirection)
      return false;
   const unsigned width = opcode & 1 ? 4 : 1;
   const uint32_t count = state.reg[kEcx];
   if (!count)
      return true;
   if (count > 0x01000000u)
      return false;
   const uint32_t size = count * width;
   uint8_t *to = memory.Place(state.reg[kEdi], size, kMemWrite);
   if (!to)
      return false;
   if (opcode < 0xa6)
   {
      const uint8_t *from = memory.Place(state.reg[kEsi], size, kMemRead);
      if (!from || (to > from && to < from + size))
         return false;
      memmove(to, from, size);
      state.reg[kEsi] += size;
   }
   else if (width == 1)
      memset(to, static_cast<int>(state.reg[kEax] & 0xff), size);
   else
      for (uint32_t i = 0; i < count; ++i)
         Put32(to + i * 4, state.reg[kEax]);
   state.reg[kEdi] += size;
   state.reg[kEcx] = 0;
   return true;
}

} // namespace

namespace osm32
{

// How an operation refers to its handler and to the operation a jump leads
// to. The PS3 has addresses of 32 bits.
#ifdef __PPU__
#define OSM32_HANDLER(label) static_cast<uint32_t>(reinterpret_cast<uintptr_t>(label))
#define OSM32_LABEL(handler) reinterpret_cast<const void *>(static_cast<uintptr_t>(handler))
#define OSM32_DISTANCE(from, to) static_cast<uint32_t>(reinterpret_cast<uintptr_t>(to))
#define OSM32_TARGET(op) reinterpret_cast<const sOp *>(static_cast<uintptr_t>((op)->target))
#else
#define OSM32_HANDLER(label) static_cast<uint32_t>(static_cast<const char *>(label) - static_cast<const char *>(m_labels[0]))
#define OSM32_LABEL(handler) (static_cast<const char *>(labels[0]) + static_cast<int32_t>(handler))
#define OSM32_DISTANCE(from, to) static_cast<uint32_t>(reinterpret_cast<const char *>(to) - reinterpret_cast<const char *>(from))
#define OSM32_TARGET(op) reinterpret_cast<const sOp *>(reinterpret_cast<const char *>(op) + static_cast<int32_t>((op)->target))
#endif

int cCore::m_mode = 1;
cCore::sStatistics cCore::m_statistics;
const void *const *cCore::m_labels = 0;

// Enough for everything that a mission's scripts run.
static const uint32_t kOperations = 32768;
// The most that one instruction becomes.
static const uint32_t kLongest = 16;

cCore::cCore()
 : m_count(0),
   m_eip(0),
   m_full(false),
   m_depth(0),
   m_entryCount(0),
   m_checking(false),
   m_pending(false),
   m_checkEip(0)
{
   if (!m_labels)
      Execute(0, 0, 0, 0, 0);
}

void cCore::Reset()
{
   m_ops.assign(kOperations, sOp());
   m_eips.assign(kOperations, 0);
   m_entries.assign(4096, sEntry());
   m_entryCount = 0;
   m_count = 0;
   m_full = false;
   m_checking = m_mode == 2;
   m_pending = false;
   // Index 0 means "nothing" elsewhere. A return without a call comes here.
   m_eip = 0xffffffffu;
   Emit(kUnresolved, 0xffffffffu, 0);
}

///////////////////////////////////////////////////////////////////////////////
// Decoding

struct cCore::sParsed
{
   unsigned opcode;    // 0x0f00 is added to those of two bytes
   unsigned length;
   bool operand16;
   bool repeat;
   bool segment;
   unsigned mod;       // 3: rm is a register
   unsigned reg;
   unsigned rm;
   int base;           // -1: none
   int index;
   unsigned scale;
   uint32_t displacement;
   uint32_t immediate; // not sign-extended
};

// The layout of the instructions: bit 0: there is a ModRM byte, the other
// bits: the size of the immediate value (8: 4, or 2 with an operand prefix).
static bool Layout(unsigned opcode, unsigned reg, unsigned *layout)
{
   enum { kModRM = 1, kByte = 2, kHalf = 4, kFull = 8 };
   unsigned result = 0;
   if (opcode >= 0x0f00)
   {
      const unsigned second = opcode & 0xff;
      if (second >= 0x80 && second <= 0x8f)
         result = kFull;
      else if ((second >= 0x90 && second <= 0x9f) ||
               (second >= 0x40 && second <= 0x4f) ||
               second == 0xa3 || second == 0xa5 || second == 0xab ||
               second == 0xad || second == 0xaf || second == 0xb3 ||
               second == 0xb6 || second == 0xb7 || second == 0xbb ||
               second == 0xbc || second == 0xbd || second == 0xbe ||
               second == 0xbf || second == 0xc0 || second == 0xc1)
         result = kModRM;
      else if (second == 0xa4 || second == 0xac || second == 0xba)
         result = kModRM | kByte;
      else if (second == 0xa2 || second == 0x31 || second >= 0xc8)
         result = 0;
      else
         return false;
   }
   else if (opcode < 0x40)
   {
      const unsigned form = opcode & 7;
      if (form < 4)
         result = kModRM;
      else if (form == 4)
         result = kByte;
      else if (form == 5)
         result = kFull;
      else
         return false; // segment registers, decimal arithmetic
   }
   else if (opcode < 0x62)
      result = 0;
   else if (opcode < 0x68)
      return false;
   else
      switch (opcode)
      {
         case 0x68: result = kFull; break;
         case 0x69: result = kModRM | kFull; break;
         case 0x6a: result = kByte; break;
         case 0x6b: result = kModRM | kByte; break;
         case 0x80: case 0x82: case 0x83: result = kModRM | kByte; break;
         case 0x81: result = kModRM | kFull; break;
         case 0x9a: case 0xea: return false;
         case 0xa0: case 0xa1: case 0xa2: case 0xa3: result = kFull; break;
         case 0xa8: result = kByte; break;
         case 0xa9: result = kFull; break;
         case 0xc0: case 0xc1: result = kModRM | kByte; break;
         case 0xc2: case 0xca: result = kHalf; break;
         case 0xc6: result = kModRM | kByte; break;
         case 0xc7: result = kModRM | kFull; break;
         case 0xc8: result = kHalf | kByte; break;
         case 0xcd: result = kByte; break;
         case 0xd4: case 0xd5: result = kByte; break;
         case 0xe8: case 0xe9: result = kFull; break;
         case 0xeb: result = kByte; break;
         case 0xf6: result = kModRM | (reg < 2 ? kByte : 0); break;
         case 0xf7: result = kModRM | (reg < 2 ? kFull : 0); break;
         case 0xfe: case 0xff: result = kModRM; break;
         default:
            if (opcode >= 0x70 && opcode <= 0x7f)
               result = kByte;
            else if (opcode >= 0x84 && opcode <= 0x8f)
               result = kModRM;
            else if (opcode >= 0xb0 && opcode <= 0xb7)
               result = kByte;
            else if (opcode >= 0xb8 && opcode <= 0xbf)
               result = kFull;
            else if (opcode >= 0xd0 && opcode <= 0xd3)
               result = kModRM;
            else if (opcode >= 0xd8 && opcode <= 0xdf)
               result = kModRM;
            else if (opcode >= 0xe0 && opcode <= 0xe7)
               result = kByte;
            break;
      }
   *layout = result;
   return true;
}

// False if the length of the instruction is not known.
template <class tParsed>
static bool ParseInstruction(const uint8_t *code, uint32_t available,
                             tParsed *in)
{
   // The longest instruction has 15 bytes.
   uint8_t copy[32] = { 0 };
   memcpy(copy, code, available < 16 ? available : 16);

   unsigned at = 0;
   in->operand16 = in->repeat = in->segment = false;
   for (; at < 4; ++at)
   {
      if (copy[at] == 0x66)
         in->operand16 = true;
      else if (copy[at] == 0xf2 || copy[at] == 0xf3)
         in->repeat = true;
      else if (copy[at] == 0x64)
         in->segment = true;
      else
         break;
   }

   in->opcode = copy[at++];
   if (in->opcode == 0x0f)
      in->opcode = 0x0f00 | copy[at++];
   unsigned layout;
   if (!Layout(in->opcode, (copy[at] >> 3) & 7, &layout))
      return false;

   in->mod = 3;
   in->reg = in->rm = 0;
   in->base = in->index = -1;
   in->scale = 0;
   in->displacement = 0;
   in->immediate = 0;
   if (layout & 1)
   {
      const uint8_t modrm = copy[at++];
      in->mod = modrm >> 6;
      in->reg = (modrm >> 3) & 7;
      in->rm = modrm & 7;
      if (in->mod != 3)
      {
         unsigned displacement = in->mod == 1 ? 1 : in->mod == 2 ? 4 : 0;
         if (in->rm == 4)
         {
            const uint8_t sib = copy[at++];
            in->scale = sib >> 6;
            if (((sib >> 3) & 7) != 4)
               in->index = (sib >> 3) & 7;
            if ((sib & 7) == 5 && in->mod == 0)
               displacement = 4;
            else
               in->base = sib & 7;
         }
         else if (in->rm == 5 && in->mod == 0)
            displacement = 4;
         else
            in->base = static_cast<int>(in->rm);

         if (displacement == 1)
            in->displacement = static_cast<uint32_t>(static_cast<int8_t>(copy[at]));
         else if (displacement == 4)
            in->displacement = Get32(copy + at);
         at += displacement;
      }
   }
   if (layout & 8)
   {
      // Jumps and addresses always have four bytes here.
      if (in->operand16)
      {
         in->immediate = Get16(copy + at);
         at += 2;
      }
      else
      {
         in->immediate = Get32(copy + at);
         at += 4;
      }
   }
   if (layout & 4)
   {
      in->immediate = Get16(copy + at);
      at += 2;
   }
   if (layout & 2)
      in->immediate = copy[at++];
   in->length = at;
   return at <= available;
}

static uint32_t SignExtend8(uint32_t value)
{
   return static_cast<uint32_t>(static_cast<int8_t>(value));
}

// The condition and the target of a conditional jump.
template <class tParsed>
static bool IsConditionalJump(const tParsed &in, uint32_t eip,
                              unsigned *condition, uint32_t *target)
{
   if (in.operand16 || in.repeat || in.segment)
      return false;
   if (in.opcode >= 0x70 && in.opcode <= 0x7f)
      *target = eip + in.length + SignExtend8(in.immediate);
   else if (in.opcode >= 0x0f80 && in.opcode <= 0x0f8f)
      *target = eip + in.length + in.immediate;
   else
      return false;
   *condition = in.opcode & 15;
   return true;
}

// Whether nobody reads the carry flag that exists at eip. inc and dec keep
// it, which is rarely of use to anyone.
template <class tParsed>
static bool IsCarryDead(const uint8_t *code, uint32_t base, uint32_t size,
                        uint32_t eip, unsigned depth)
{
   for (unsigned i = 0; i < 16; ++i)
   {
      tParsed in;
      if (eip - base >= size ||
          !ParseInstruction(code + (eip - base), size - (eip - base), &in))
         return false;
      const unsigned opcode = in.opcode;
      unsigned condition;
      uint32_t target;
      if (IsConditionalJump(in, eip, &condition, &target))
      {
         if (kFastCondition[condition] < 2 || condition == 6 ||
             condition == 7 || depth >= 3 ||
             !IsCarryDead<tParsed>(code, base, size, target, depth + 1))
            return false;
      }
      else if (opcode < 0x40)
         return (opcode & 0x38) != 0x10 && (opcode & 0x38) != 0x18;
      else if (opcode >= 0x80 && opcode <= 0x83)
         return in.reg != 2 && in.reg != 3;
      else if (opcode == 0x84 || opcode == 0x85 || opcode == 0xa8 ||
               opcode == 0xa9 || opcode == 0x69 || opcode == 0x6b ||
               opcode == 0x0faf)
         return true;
      else if (opcode == 0xf6 || opcode == 0xf7)
      {
         if (in.reg != 2)
            return true;
      }
      else if (opcode == 0xc2 || opcode == 0xc3 || opcode == 0xe8)
         return true; // no compiler passes it to a caller or a callee
      else if (opcode == 0xe9 || opcode == 0xeb)
      {
         eip += in.length + (opcode == 0xeb ? SignExtend8(in.immediate)
                                            : in.immediate);
         continue;
      }
      else if (!((opcode >= 0x40 && opcode < 0x60) || opcode == 0x68 ||
                 opcode == 0x6a || (opcode >= 0x88 && opcode <= 0x8b) ||
                 opcode == 0x8d || opcode == 0x90 || opcode == 0x99 ||
                 (opcode >= 0xa0 && opcode <= 0xa5) || opcode == 0xaa ||
                 opcode == 0xab || (opcode >= 0xb0 && opcode <= 0xbf) ||
                 opcode == 0xc6 || opcode == 0xc7 || opcode == 0xc9 ||
                 opcode == 0xfe || opcode == 0xff || opcode == 0x0fb6 ||
                 opcode == 0x0fb7 || opcode == 0x0fbe || opcode == 0x0fbf))
         return false;
      eip += in.length;
   }
   return false;
}

uint32_t cCore::Lookup(uint32_t eip) const
{
   const uint32_t mask = static_cast<uint32_t>(m_entries.size()) - 1;
   for (uint32_t i = (eip * 0x9e3779b1u) >> 12;; ++i)
   {
      const sEntry &entry = m_entries[i & mask];
      if (entry.eip == eip)
         return entry.index;
      if (!entry.eip)
         return 0;
   }
}

void cCore::Register(uint32_t eip, uint32_t index)
{
   if (!eip)
      return;
   if (m_entryCount * 2 >= m_entries.size())
   {
      std::vector<sEntry> old(m_entries.size() * 2);
      old.swap(m_entries);
      m_entryCount = 0;
      for (size_t i = 0; i < old.size(); ++i)
         if (old[i].eip)
            Register(old[i].eip, old[i].index);
   }
   const uint32_t mask = static_cast<uint32_t>(m_entries.size()) - 1;
   uint32_t i = (eip * 0x9e3779b1u) >> 12;
   while (m_entries[i & mask].eip)
      ++i;
   m_entries[i & mask].eip = eip;
   m_entries[i & mask].index = index;
   ++m_entryCount;
}

uint32_t cCore::Emit(unsigned handler, uint32_t a, uint32_t b)
{
   sOp &op = m_ops[m_count];
   op.handler = OSM32_HANDLER(m_labels[handler]);
   op.a = a;
   op.b = b;
   op.target = 0;
   m_eips[m_count] = m_eip;
   ++m_statistics.operations;
   return m_count++;
}

void cCore::Point(uint32_t index, uint32_t to)
{
   m_ops[index].target = OSM32_DISTANCE(&m_ops[index], &m_ops[to]);
}

// The column and the displacement of an instruction's address.
void cCore::EmitPlace(const sParsed &in, unsigned *column,
                      uint32_t *displacement)
{
   if (in.index < 0)
   {
      *column = in.base < 0 ? static_cast<unsigned>(kNoRegister)
                            : static_cast<unsigned>(in.base);
      *displacement = in.displacement;
      return;
   }
   const unsigned row = in.base < 0 ? 8 : static_cast<unsigned>(in.base);
   Emit((in.scale ? kIndex4 : kIndex) + row * 8 + static_cast<unsigned>(in.index),
        in.displacement);
   *column = kAddressRegister;
   *displacement = 0;
}

// Decodes from eip until the code goes on somewhere else. False if there is
// no room left.
bool cCore::Decode(const uint8_t *code, uint32_t base, uint32_t size,
                   uint32_t eip)
{
   m_links.clear();
   for (bool more = true; more;)
   {
      if (m_count + kLongest + m_links.size() + 1 > m_ops.size())
      {
         m_full = true;
         if (m_count + m_links.size() + 1 > m_ops.size())
            return false;
         m_eip = eip;
         Point(m_count, m_count);
         Emit(kUnresolved, eip, 0);
         break;
      }

      m_eip = eip;
      if (Lookup(eip))
      {
         const uint32_t index = Emit(kJump);
         Point(index, Lookup(eip));
         break;
      }

      sParsed in;
      const bool parsed = eip - base < size &&
         ParseInstruction(code + (eip - base), size - (eip - base), &in);

      // An unconditional jump needs no operation if its target comes next.
      if (parsed && !m_checking && !in.operand16 && !in.repeat &&
          !in.segment && (in.opcode == 0xe9 || in.opcode == 0xeb))
      {
         Register(eip, m_count);
         const uint32_t from = eip;
         eip += in.length + (in.opcode == 0xeb ? SignExtend8(in.immediate)
                                               : in.immediate);
         if (eip == from) // an endless loop
         {
            const uint32_t index = Emit(kJump);
            Point(index, index);
            break;
         }
         continue;
      }

      const uint32_t first = m_count;
      Register(eip, first);
      if (m_checking)
         Emit(kCheck, eip, 1);
      const uint32_t start = m_count;
      unsigned instructions = 1;
      if (!parsed)
      {
         Emit(kStep);
         break;
      }
      ++m_statistics.instructions;

      uint32_t after = eip + in.length;
      const bool memory = in.mod != 3;
      const bool odd = in.operand16 || in.repeat || in.segment ||
                       (memory && in.index >= 0 && (in.scale & 1));
      const unsigned opcode = in.opcode;
      unsigned column = 0;
      uint32_t displacement = 0;

      // A comparison together with the conditional jump after it.
      sParsed next;
      unsigned condition = 0;
      uint32_t target = 0;
      const bool jumps = after - base < size &&
         ParseInstruction(code + (after - base), size - (after - base), &next) &&
         IsConditionalJump(next, after, &condition, &target) &&
         kFastCondition[condition] >= 0;
      bool joined = false;
      // ... of the register (or t) with a value
      #define OSM32_COMPARE(reg, value) \
         { \
            if (jumps) \
            { \
               const uint32_t index = Emit(kCompareJump + \
                  static_cast<unsigned>(kFastCondition[condition]) * 9 + (reg), 0, (value)); \
               sLink link = { index, target }; \
               m_links.push_back(link); \
               joined = true; \
            } \
            else \
               Emit(kAluImmediate + kAluCompare * 9 + (reg), 0, (value)); \
         }
      // ... of the byte in t with a value
      #define OSM32_COMPARE8(value) \
         { \
            if (jumps) \
            { \
               const uint32_t index = Emit(kCompare8Jump + \
                  static_cast<unsigned>(kFastCondition[condition]), 0, (value) << 24); \
               sLink link = { index, target }; \
               m_links.push_back(link); \
               joined = true; \
            } \
            else \
               Emit(kCompare8, 0, (value) << 24); \
         }
      const uint8_t *bytes = code + (eip - base);
      const uint32_t left = size - (eip - base);
      #define OSM32_FOLLOWS(offset, value) (left > (offset) && bytes[offset] == (value))

      if (!odd)
      switch (opcode)
      {
         case 0x00: case 0x01: case 0x02: case 0x03:
         case 0x08: case 0x09: case 0x0a: case 0x0b:
         case 0x20: case 0x21: case 0x22: case 0x23:
         case 0x28: case 0x29: case 0x2a: case 0x2b:
         case 0x30: case 0x31: case 0x32: case 0x33:
         case 0x38: case 0x39: case 0x3a: case 0x3b:
         {
            const unsigned operation = static_cast<unsigned>(kAluOperation[opcode >> 3]);
            const bool toRegister = (opcode & 2) != 0;
            if (!(opcode & 1))
            {
               if (memory && !toRegister)
                  break;
               const unsigned to = toRegister ? in.reg : in.rm;
               if (memory)
               {
                  EmitPlace(in, &column, &displacement);
                  Emit(kLoadByteT + column, displacement);
               }
               else
                  Emit(kByteToT + (toRegister ? in.rm : in.reg));
               if (!memory && in.reg == in.rm && (operation == 1 || operation == kAluAnd))
                  OSM32_COMPARE8(0u)
               else
                  Emit(kAlu8T + operation * 8 + to);
               break;
            }
            if (!memory)
            {
               const unsigned to = toRegister ? in.reg : in.rm;
               const unsigned from = toRegister ? in.rm : in.reg;
               if (to == from && opcode >= 0x30 && opcode < 0x38)
                  Emit(kZero + to);
               else if (to == from && (operation == 1 || operation == kAluAnd))
                  OSM32_COMPARE(to, 0u)
               else
               {
                  Emit(kMove + kTemporary * 10 + from);
                  Emit(kAluT + operation * 8 + to);
               }
               break;
            }
            EmitPlace(in, &column, &displacement);
            Emit(kLoad + kTemporary * 10 + column, displacement);
            if (toRegister)
               Emit(kAluT + operation * 8 + in.reg);
            else
            {
               Emit(kAluToT + operation * 8 + in.reg);
               if (operation != kAluCompare)
                  Emit(kStore + kTemporary * 10 + column, displacement);
            }
            break;
         }

         case 0x04: case 0x0c: case 0x24: case 0x2c: case 0x34: case 0x3c:
         {
            const unsigned operation = static_cast<unsigned>(kAluOperation[opcode >> 3]);
            if (operation == kAluCompare)
            {
               Emit(kByteToT);
               OSM32_COMPARE8(in.immediate)
               break;
            }
            Emit(kMoveImmediate + kTemporary, 0, in.immediate);
            Emit(kAlu8T + operation * 8);
            break;
         }

         case 0x05: case 0x0d: case 0x25: case 0x2d: case 0x35: case 0x3d:
         {
            const unsigned operation = static_cast<unsigned>(kAluOperation[opcode >> 3]);
            if (operation == kAluCompare)
               OSM32_COMPARE(0u, in.immediate)
            else
               Emit(kAluImmediate + operation * 9, 0, in.immediate);
            break;
         }

         case 0x40: case 0x41: case 0x42: case 0x43:
         case 0x44: case 0x45: case 0x46: case 0x47:
         case 0x48: case 0x49: case 0x4a: case 0x4b:
         case 0x4c: case 0x4d: case 0x4e: case 0x4f:
            if (!IsCarryDead<sParsed>(code, base, size, after, 0))
               Emit(kStoreFlags);
            Emit((opcode < 0x48 ? kInc : kDec) + (opcode & 7));
            break;

         case 0x50: case 0x51: case 0x52: case 0x53:
         case 0x54: case 0x55: case 0x56: case 0x57:
            if (opcode == 0x53 && OSM32_FOLLOWS(1, 0x56) && OSM32_FOLLOWS(2, 0x57))
            {
               Emit(kPushBSD);
               after += 2;
               instructions = 3;
            }
            else if (opcode == 0x53 && OSM32_FOLLOWS(1, 0x56))
            {
               Emit(kPushBS);
               after += 1;
               instructions = 2;
            }
            else if (opcode == 0x56 && OSM32_FOLLOWS(1, 0x57))
            {
               Emit(kPushSD);
               after += 1;
               instructions = 2;
            }
            else if (opcode == 0x55 && ((OSM32_FOLLOWS(1, 0x8b) && OSM32_FOLLOWS(2, 0xec)) ||
                                        (OSM32_FOLLOWS(1, 0x89) && OSM32_FOLLOWS(2, 0xe5))))
            {
               after += 2;
               instructions = 2;
               if (OSM32_FOLLOWS(3, 0x83) && OSM32_FOLLOWS(4, 0xec) && left > 5)
               {
                  Emit(kFrameSub, 0, SignExtend8(bytes[5]));
                  after += 3;
                  instructions = 3;
               }
               else if (OSM32_FOLLOWS(3, 0x81) && OSM32_FOLLOWS(4, 0xec) && left > 8)
               {
                  Emit(kFrameSub, 0, Get32(bytes + 5));
                  after += 6;
                  instructions = 3;
               }
               else
                  Emit(kFrame);
            }
            else
               Emit(kPush + (opcode & 7));
            break;

         case 0x58: case 0x59: case 0x5a: case 0x5b:
         case 0x5c: case 0x5d: case 0x5e: case 0x5f:
            if (opcode == 0x5f && OSM32_FOLLOWS(1, 0x5e) && OSM32_FOLLOWS(2, 0x5b))
            {
               Emit(kPopDSB);
               after += 2;
               instructions = 3;
            }
            else if (opcode == 0x5f && OSM32_FOLLOWS(1, 0x5e))
            {
               Emit(kPopDS);
               after += 1;
               instructions = 2;
            }
            else if (opcode == 0x5e && OSM32_FOLLOWS(1, 0x5b))
            {
               Emit(kPopSB);
               after += 1;
               instructions = 2;
            }
            else
               Emit(kPop + (opcode & 7));
            break;

         case 0x68:
            Emit(kPushImmediate, 0, in.immediate);
            break;
         case 0x6a:
            Emit(kPushImmediate, 0, SignExtend8(in.immediate));
            break;

         case 0x70: case 0x71: case 0x72: case 0x73:
         case 0x74: case 0x75: case 0x76: case 0x77:
         case 0x78: case 0x79: case 0x7a: case 0x7b:
         case 0x7c: case 0x7d: case 0x7e: case 0x7f:
         case 0x0f80: case 0x0f81: case 0x0f82: case 0x0f83:
         case 0x0f84: case 0x0f85: case 0x0f86: case 0x0f87:
         case 0x0f88: case 0x0f89: case 0x0f8a: case 0x0f8b:
         case 0x0f8c: case 0x0f8d: case 0x0f8e: case 0x0f8f:
         {
            unsigned own = 0;
            sLink link = { m_count, 0 };
            IsConditionalJump(in, eip, &own, &link.eip);
            if (kFastCondition[own] >= 0)
               Emit(kJumpIf + static_cast<unsigned>(kFastCondition[own]), own);
            else
               Emit(kJumpAny, own);
            m_links.push_back(link);
            break;
         }

         case 0x80:
            if (kAluOperation[in.reg] < 0 || (memory && in.reg != 7))
               break;
            if (in.reg == 7)
            {
               if (memory)
               {
                  EmitPlace(in, &column, &displacement);
                  Emit(kLoadByteT + column, displacement);
               }
               else
                  Emit(kByteToT + in.rm);
               OSM32_COMPARE8(in.immediate)
               break;
            }
            Emit(kMoveImmediate + kTemporary, 0, in.immediate);
            Emit(kAlu8T + static_cast<unsigned>(kAluOperation[in.reg]) * 8 + in.rm);
            break;

         case 0x81: case 0x83:
         {
            if (kAluOperation[in.reg] < 0)
               break;
            const unsigned operation = static_cast<unsigned>(kAluOperation[in.reg]);
            const uint32_t value = opcode == 0x83 ? SignExtend8(in.immediate)
                                                  : in.immediate;
            unsigned reg = in.rm;
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kLoad + kTemporary * 10 + column, displacement);
               reg = kTemporary;
            }
            if (operation == kAluCompare)
            {
               OSM32_COMPARE(reg, value)
               break;
            }
            Emit(kAluImmediate + operation * 9 + reg, 0, value);
            if (memory)
               Emit(kStore + kTemporary * 10 + column, displacement);
            break;
         }

         case 0x84:
            if (memory || in.reg != in.rm)
               break;
            Emit(kByteToT + in.rm);
            OSM32_COMPARE8(0u)
            break;

         case 0x85:
            if (!memory && in.reg == in.rm)
            {
               OSM32_COMPARE(in.rm, 0u)
               break;
            }
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kLoad + kTemporary * 10 + column, displacement);
            }
            else
               Emit(kMove + kTemporary * 10 + in.rm);
            Emit(kAluToT + kAluTest * 8 + in.reg);
            break;

         case 0x88:
            Emit(kByteToT + in.reg);
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kStoreByteT + column, displacement);
            }
            else
               Emit(kTToByte + in.rm);
            break;

         case 0x89:
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kStore + in.reg * 10 + column, displacement);
            }
            else
               Emit(kMove + in.rm * 10 + in.reg);
            break;

         case 0x8a:
            if (!memory)
            {
               Emit(kByteToT + in.rm);
               Emit(kTToByte + in.reg);
               break;
            }
            EmitPlace(in, &column, &displacement);
            if (in.reg < 4)
               Emit(kLoadByte + in.reg * 10 + column, displacement);
            else
            {
               Emit(kLoadByteT + column, displacement);
               Emit(kTToByte + in.reg);
            }
            break;

         case 0x8b:
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kLoad + in.reg * 10 + column, displacement);
            }
            else
               Emit(kMove + in.reg * 10 + in.rm);
            break;

         case 0x8d:
            if (!memory)
               break;
            if (in.index >= 0)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kMove + in.reg * 10 + 9);
            }
            else if (in.base < 0)
               Emit(kMoveImmediate + in.reg, 0, in.displacement);
            else
               Emit(kLea + in.reg * 8 + static_cast<unsigned>(in.base),
                    in.displacement);
            break;

         case 0x90:
            Emit(kNop);
            break;

         case 0x99:
            Emit(kSignEax);
            break;

         case 0xa0:
            Emit(kLoadByte + kNoRegister, in.immediate);
            break;
         case 0xa1:
            Emit(kLoad + kNoRegister, in.immediate);
            break;
         case 0xa2:
            Emit(kByteToT);
            Emit(kStoreByteT + kNoRegister, in.immediate);
            break;
         case 0xa3:
            Emit(kStore + kNoRegister, in.immediate);
            break;

         case 0xa8:
            Emit(kByteToT);
            Emit(kAluImmediate + kAluAnd * 9 + kTemporary, 0, in.immediate);
            OSM32_COMPARE8(0u)
            break;
         case 0xa9:
            Emit(kAluImmediate + kAluTest * 9, 0, in.immediate);
            break;

         case 0xb0: case 0xb1: case 0xb2: case 0xb3:
         case 0xb4: case 0xb5: case 0xb6: case 0xb7:
            Emit(kMoveImmediate + kTemporary, 0, in.immediate);
            Emit(kTToByte + (opcode & 7));
            break;

         case 0xb8: case 0xb9: case 0xba: case 0xbb:
         case 0xbc: case 0xbd: case 0xbe: case 0xbf:
            Emit(kMoveImmediate + (opcode & 7), 0, in.immediate);
            break;

         case 0xc1: case 0xd1:
         {
            const uint32_t count = opcode == 0xd1 ? 1 : in.immediate & 31;
            if (memory || !count || in.reg < 4)
               break;
            Emit((in.reg == 5 ? kShr : in.reg == 7 ? kSar : kShl) + in.rm,
                 0, count);
            break;
         }

         case 0xc2: case 0xc3:
            Emit(kReturn, in.immediate);
            more = false;
            break;

         case 0xc6:
            Emit(kMoveImmediate + kTemporary, 0, in.immediate);
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kStoreByteT + column, displacement);
            }
            else
               Emit(kTToByte + in.rm);
            break;

         case 0xc7:
            if (memory)
            {
               Emit(kMoveImmediate + kTemporary, 0, in.immediate);
               EmitPlace(in, &column, &displacement);
               Emit(kStore + kTemporary * 10 + column, displacement);
            }
            else
               Emit(kMoveImmediate + in.rm, 0, in.immediate);
            break;

         case 0xc9:
            if (OSM32_FOLLOWS(1, 0xc3) || (OSM32_FOLLOWS(1, 0xc2) && left > 3))
            {
               Emit(kLeaveReturn, bytes[1] == 0xc2 ? Get16(bytes + 2) : 0);
               instructions = 2;
               more = false;
            }
            else
               Emit(kLeave);
            break;

         case 0xe8:
         {
            sLink link = { Emit(kCall, after), after + in.immediate };
            m_links.push_back(link);
            break;
         }

         case 0xe9: case 0xeb:
         {
            sLink link = { Emit(kJump), after + (opcode == 0xeb ?
               SignExtend8(in.immediate) : in.immediate) };
            m_links.push_back(link);
            more = false;
            break;
         }

         case 0xf6:
            if (in.reg != 0)
               break;
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kLoadByteT + column, displacement);
            }
            else
               Emit(kByteToT + in.rm);
            Emit(kAluImmediate + kAluAnd * 9 + kTemporary, 0, in.immediate);
            OSM32_COMPARE8(0u)
            break;

         case 0xf7:
            if (in.reg == 0)
            {
               unsigned reg = in.rm;
               if (memory)
               {
                  EmitPlace(in, &column, &displacement);
                  Emit(kLoad + kTemporary * 10 + column, displacement);
                  reg = kTemporary;
               }
               Emit(kAluImmediate + kAluTest * 9 + reg, 0, in.immediate);
            }
            else if (!memory && in.reg == 2)
               Emit(kNot + in.rm);
            else if (!memory && in.reg == 3)
               Emit(kNegate + in.rm);
            break;

         case 0xff:
         {
            if (in.reg != 0 && in.reg != 1 && in.reg != 2 && in.reg != 4 &&
                in.reg != 6)
               break;
            if (!memory && in.reg < 2)
            {
               if (!IsCarryDead<sParsed>(code, base, size, after, 0))
                  Emit(kStoreFlags);
               Emit((in.reg ? kDec : kInc) + in.rm);
               break;
            }
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit(kLoad + kTemporary * 10 + column, displacement);
            }
            else
               Emit(kMove + kTemporary * 10 + in.rm);
            if (in.reg < 2)
            {
               if (!IsCarryDead<sParsed>(code, base, size, after, 0))
                  Emit(kStoreFlags);
               Emit((in.reg ? kDec : kInc) + kTemporary);
               Emit(kStore + kTemporary * 10 + column, displacement);
            }
            else if (in.reg == 2)
            {
               // Nothing has been called yet: operation 0 reports an error.
               Point(Emit(kCallT, after), 0);
            }
            else if (in.reg == 4)
            {
               Emit(kJumpT);
               more = false;
            }
            else
               Emit(kPush + kTemporary);
            break;
         }

         case 0x0fb6: case 0x0fb7: case 0x0fbe: case 0x0fbf:
         {
            const bool half = (opcode & 1) != 0;
            if (!memory && half)
               break;
            if (memory)
            {
               EmitPlace(in, &column, &displacement);
               Emit((half ? kLoadHalfT : kLoadByteT) + column, displacement);
            }
            else
               Emit(kByteToT + in.rm);
            if (opcode < 0x0fbe)
               Emit(kMove + in.reg * 10 + kTemporary);
            else
               Emit((half ? kSignHalf : kSignByte) + in.reg);
            break;
         }
      }
      else if (in.repeat && !in.operand16 && !in.segment &&
               (opcode == 0xa4 || opcode == 0xa5 || opcode == 0xaa ||
                opcode == 0xab))
         Emit(kRepeat, 0, opcode);

      if (joined)
      {
         after += next.length;
         instructions = 2;
      }
      if (m_count == start) // everything else
         Emit(kStep, after);
      if (m_checking)
         m_ops[first].b = instructions;
      eip = after;

      #undef OSM32_COMPARE
      #undef OSM32_COMPARE8
      #undef OSM32_FOLLOWS
   }

   // Where the jumps lead. Code that nobody has run yet is decoded when the
   // jump is taken for the first time.
   for (size_t i = 0; i < m_links.size(); ++i)
   {
      const sLink &link = m_links[i];
      uint32_t to = Lookup(link.eip);
      if (!to)
      {
         m_eip = link.eip;
         to = Emit(kUnresolved, link.eip, link.index);
      }
      Point(link.index, to);
   }
   return true;
}

const cCore::sOp *cCore::Find(cCpu *cpu, uint32_t eip)
{
   uint32_t index = Lookup(eip);
   if (!index)
   {
      const uint8_t *code;
      uint32_t base, size;
      if (m_full || !eip ||
          !cpu->Memory().GetRegion(eip, kMemExecute, &code, &base, &size) ||
          !Decode(code, base, size, eip))
         return 0;
      index = Lookup(eip);
      if (!index)
         return 0;
   }
   return &m_ops[index];
}

const cCore::sOp *cCore::Resolve(cCpu *cpu, uint32_t source, uint32_t eip)
{
   const sOp *to = Find(cpu, eip);
   if (to && source)
      Point(source, static_cast<uint32_t>(to - &m_ops[0]));
   return to;
}

///////////////////////////////////////////////////////////////////////////////
// Mode 2: each instruction also runs in cCpu::Step, before its operations do,
// and is undone. Before the next one both results are compared.

void cCore::Compare(cCpu *cpu, bool carryKnown)
{
   m_pending = false;
   ++m_statistics.checked;
   const sCpuState &state = cpu->State();
   const uint32_t mask = carryKnown ? 0xffffffffu : ~kFlagCarry;
   const char *what = 0;
   if (memcmp(state.reg, m_expected.reg, sizeof(state.reg)))
      what = "registers";
   else if (state.eip != m_expected.eip)
      what = "address";
   else if ((state.eflags ^ m_expected.eflags) & mask)
      what = "flags";
   else if (memcmp(state.x87, m_expected.x87, sizeof(state.x87)) ||
            state.x87Depth != m_expected.x87Depth ||
            state.x87Status != m_expected.x87Status ||
            state.x87Control != m_expected.x87Control)
      what = "x87";
   else
      for (size_t i = 0; i < m_writes.size() && !what; ++i)
      {
         const cMemory::sWrite &write = m_writes[i];
         if (!memcmp(write.bytes, write.after, write.size))
            continue;
         bool later = false;
         for (size_t j = i + 1; j < m_writes.size() && !later; ++j)
            later = m_writes[j].bytes < write.bytes + write.size &&
                    write.bytes < m_writes[j].bytes + m_writes[j].size;
         if (!later)
            what = "memory";
      }
   if (!what)
      return;

   if (++m_statistics.different <= 40)
   {
      uint8_t code[8] = { 0 };
      for (unsigned i = 0; i < sizeof(code); ++i)
         cpu->Memory().Read8(m_checkEip + i, &code[i], 0);
      OSM32_LOG("[osm] %s differ at %08x: %02x %02x %02x %02x %02x %02x %02x %02x\n",
              what, static_cast<unsigned>(m_checkEip), code[0], code[1],
              code[2], code[3], code[4], code[5], code[6], code[7]);
      for (int i = 0; i < 2; ++i)
      {
         const sCpuState &one = i ? m_expected : state;
         OSM32_LOG("[osm]   %s %08x %08x %08x %08x %08x %08x %08x %08x eip %08x flags %08x\n",
                 i ? "right" : "core ", static_cast<unsigned>(one.reg[0]),
                 static_cast<unsigned>(one.reg[1]), static_cast<unsigned>(one.reg[2]),
                 static_cast<unsigned>(one.reg[3]), static_cast<unsigned>(one.reg[4]),
                 static_cast<unsigned>(one.reg[5]), static_cast<unsigned>(one.reg[6]),
                 static_cast<unsigned>(one.reg[7]), static_cast<unsigned>(one.eip),
                 static_cast<unsigned>(one.eflags));
      }
   }
   m_expected = state;
}

void cCore::Check(cCpu *cpu, unsigned instructions, bool carryKnown)
{
   sCpuState &state = cpu->State();
   const sCpuState own = state;
   if (m_pending)
   {
      Compare(cpu, carryKnown);
      // The reference goes on from its own state: if an operation has left
      // the carry flag open although it is needed, the results will differ.
      state.eflags = m_expected.eflags;
   }
   m_checkEip = state.eip;
   m_writes.clear();
   cpu->Memory().SetLog(&m_writes);
   bool done = true;
   for (unsigned i = 0; i < instructions && done; ++i)
      done = cpu->Step(0);
   cpu->Memory().SetLog(0);
   m_expected = state;
   state = own;
   for (size_t i = m_writes.size(); i; --i)
      memcpy(m_writes[i - 1].bytes, m_writes[i - 1].before, m_writes[i - 1].size);
   m_pending = done;
}

///////////////////////////////////////////////////////////////////////////////
// Running

cCpu::eRunResult cCore::Run(cCpu *cpu, uint32_t stopAddress,
                            uint64_t instructionLimit, std::string *error)
{
   if (!m_depth && (m_ops.empty() || m_full || m_checking != (m_mode == 2)))
      Reset();
   ++m_depth;
   const cCpu::eRunResult result =
      Execute(this, cpu, stopAddress, instructionLimit, error);
   --m_depth;
   return result;
}

// Calls M(row, column) for all columns of a row.
#define COLUMNS8(M, r)  M(r, 0) M(r, 1) M(r, 2) M(r, 3) M(r, 4) M(r, 5) M(r, 6) M(r, 7)
#define COLUMNS9(M, r)  COLUMNS8(M, r) M(r, 8)
#define COLUMNS10(M, r) COLUMNS9(M, r) M(r, 9)
#define ROWS4(C, M)  C(M, 0) C(M, 1) C(M, 2) C(M, 3)
#define ROWS6(C, M)  ROWS4(C, M) C(M, 4) C(M, 5)
#define ROWS7(C, M)  ROWS6(C, M) C(M, 6)
#define ROWS8(C, M)  ROWS7(C, M) C(M, 7)
#define ROWS9(C, M)  ROWS8(C, M) C(M, 8)
#define ROWS12(C, M) ROWS9(C, M) C(M, 9) C(M, 10) C(M, 11)
#define EACH8(M) M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7)
#define EACH9(M) EACH8(M) M(8)
#define EACH10(M) EACH9(M) M(9)
#define EACH12(M) EACH10(M) M(10) M(11)

// The registers in rows, as the base of an address and as a source.
#define R0 r0
#define R1 r1
#define R2 r2
#define R3 r3
#define R4 r4
#define R5 r5
#define R6 r6
#define R7 r7
#define R8 t
#define B0 r0
#define B1 r1
#define B2 r2
#define B3 r3
#define B4 r4
#define B5 r5
#define B6 r6
#define B7 r7
#define B8 address
#define B9 0u
#define S0 r0
#define S1 r1
#define S2 r2
#define S3 r3
#define S4 r4
#define S5 r5
#define S6 r6
#define S7 r7
#define S8 t
#define S9 address
#define BYTE0 (r0 & 0xff)
#define BYTE1 (r1 & 0xff)
#define BYTE2 (r2 & 0xff)
#define BYTE3 (r3 & 0xff)
#define BYTE4 ((r0 >> 8) & 0xff)
#define BYTE5 ((r1 >> 8) & 0xff)
#define BYTE6 ((r2 >> 8) & 0xff)
#define BYTE7 ((r3 >> 8) & 0xff)
#define SET_LOW(r, value)  r = (r & 0xffffff00u) | ((value) & 0xff)
#define SET_HIGH(r, value) r = (r & 0xffff00ffu) | (((value) & 0xff) << 8)
#define SET_BYTE0(value) SET_LOW(r0, value)
#define SET_BYTE1(value) SET_LOW(r1, value)
#define SET_BYTE2(value) SET_LOW(r2, value)
#define SET_BYTE3(value) SET_LOW(r3, value)
#define SET_BYTE4(value) SET_HIGH(r0, value)
#define SET_BYTE5(value) SET_HIGH(r1, value)
#define SET_BYTE6(value) SET_HIGH(r2, value)
#define SET_BYTE7(value) SET_HIGH(r3, value)

#define LIKELY(x)   __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

// The next operation, or the one that the current one points to.
#define DISPATCH() goto *OSM32_LABEL(op->handler)
#define NEXT() do { ++op; DISPATCH(); } while (0)
#define TAKE() do { if (UNLIKELY(--budget < 0)) goto exhausted; op = OSM32_TARGET(op); DISPATCH(); } while (0)

// The host's address p of a guest address. What does not lie in guest memory
// goes to cCpu::Step, and so does the whole instruction: nothing visible may
// have changed before.
#define PLACE(p, where) \
   { \
      const cMemory::sSlot &slot = slots[(where) >> 28]; \
      const uint32_t offset = (where) - slot.base; \
      if (UNLIKELY(offset > slot.last)) goto fallback; \
      p = slot.bytes + offset; \
   }
#define PLACE_STACK(p, where) \
   if (LIKELY(((where) >> 20) == (kStackBase >> 20))) \
      p = stack + ((where) & (kStackSize - 1)); \
   else \
      PLACE(p, where)
#define PLACE0 PLACE
#define PLACE1 PLACE
#define PLACE2 PLACE
#define PLACE3 PLACE
#define PLACE4 PLACE_STACK
#define PLACE5 PLACE_STACK
#define PLACE6 PLACE
#define PLACE7 PLACE
#define PLACE8 PLACE
#define PLACE9 PLACE

// The registers to and from the state.
#define SAVE_REGISTERS() \
   do { state->reg[0] = r0; state->reg[1] = r1; state->reg[2] = r2; state->reg[3] = r3; \
        state->reg[4] = r4; state->reg[5] = r5; state->reg[6] = r6; state->reg[7] = r7; } while (0)
#define SAVE() \
   do { SAVE_REGISTERS(); carryKnown = kind != kFlagsInc && kind != kFlagsDec; \
        state->eflags = Flags(state->eflags, kind, fl, fr); kind = kFlagsStored; } while (0)
#define RESTORE() \
   do { r0 = state->reg[0]; r1 = state->reg[1]; r2 = state->reg[2]; r3 = state->reg[3]; \
        r4 = state->reg[4]; r5 = state->reg[5]; r6 = state->reg[6]; r7 = state->reg[7]; } while (0)

// What an operation does with two values, and the flags it leaves.
#define ALU0(r, value) { const uint32_t a = r, b = value; r = a + b; fl = a; fr = b; kind = kFlagsAdd; NEXT(); }
#define ALU1(r, value) { r |= value; fl = r; fr = 0; kind = kFlagsSub; NEXT(); }
#define ALU2(r, value) { r &= value; fl = r; fr = 0; kind = kFlagsSub; NEXT(); }
#define ALU3(r, value) { const uint32_t a = r, b = value; r = a - b; fl = a; fr = b; kind = kFlagsSub; NEXT(); }
#define ALU4(r, value) { r ^= value; fl = r; fr = 0; kind = kFlagsSub; NEXT(); }
#define ALU5(r, value) { fl = r; fr = value; kind = kFlagsSub; NEXT(); }
#define ALU6(r, value) { fl = r & (value); fr = 0; kind = kFlagsSub; NEXT(); }
// The same with bytes in the upper eight bits.
#define BYTE_ALU0(set, a, b) { fl = a; fr = b; set((fl + fr) >> 24); kind = kFlagsAdd8; NEXT(); }
#define BYTE_ALU1(set, a, b) { fl = a | b; fr = 0; set(fl >> 24); kind = kFlagsSub8; NEXT(); }
#define BYTE_ALU2(set, a, b) { fl = a & b; fr = 0; set(fl >> 24); kind = kFlagsSub8; NEXT(); }
#define BYTE_ALU3(set, a, b) { fl = a; fr = b; set((fl - fr) >> 24); kind = kFlagsSub8; NEXT(); }
#define BYTE_ALU4(set, a, b) { fl = a ^ b; fr = 0; set(fl >> 24); kind = kFlagsSub8; NEXT(); }
#define BYTE_ALU5(set, a, b) { fl = a; fr = b; kind = kFlagsSub8; NEXT(); }

// The conditions in the order of kFastCondition. The first two and 4 and 5
// need the carry flag, which inc and dec do not have.
#define IF0 (fl < fr)
#define IF1 (fl >= fr)
#define IF2 (fl == fr)
#define IF3 (fl != fr)
#define IF4 (fl <= fr)
#define IF5 (fl > fr)
#define IF6 (static_cast<int32_t>(fl - fr) < 0)
#define IF7 (static_cast<int32_t>(fl - fr) >= 0)
#define IF8 (static_cast<int32_t>(fl) < static_cast<int32_t>(fr))
#define IF9 (static_cast<int32_t>(fl) >= static_cast<int32_t>(fr))
#define IF10 (static_cast<int32_t>(fl) <= static_cast<int32_t>(fr))
#define IF11 (static_cast<int32_t>(fl) > static_cast<int32_t>(fr))
#define KIND0 kFlagsSub8
#define KIND1 kFlagsSub8
#define KIND2 kFlagsInc
#define KIND3 kFlagsInc
#define KIND4 kFlagsSub8
#define KIND5 kFlagsSub8
#define KIND6 kFlagsInc
#define KIND7 kFlagsInc
#define KIND8 kFlagsInc
#define KIND9 kFlagsInc
#define KIND10 kFlagsInc
#define KIND11 kFlagsInc

__attribute__((noinline, noclone))
cCpu::eRunResult cCore::Execute(cCore *core, cCpu *cpu, uint32_t stopAddress,
                                uint64_t instructionLimit, std::string *error)
{
   // In the order of eHandler.
   #define TWO(name, r, c) &&name##_##r##_##c,
   #define ONE(name, r)    &&name##_##r,
   #define LOAD(r, c) TWO(Load, r, c)
   #define STORE(r, c) TWO(Store, r, c)
   #define LOAD_BYTE(r, c) TWO(LoadByte, r, c)
   #define LOAD_BYTE_T(c) ONE(LoadByteT, c)
   #define LOAD_HALF_T(c) ONE(LoadHalfT, c)
   #define STORE_BYTE_T(c) ONE(StoreByteT, c)
   #define MOVE(r, c) TWO(Move, r, c)
   #define LEA(r, c) TWO(Lea, r, c)
   #define INDEX(r, c) TWO(Index, r, c)
   #define INDEX4(r, c) TWO(Index4, r, c)
   #define MOVE_IMMEDIATE(r) ONE(MoveImmediate, r)
   #define ZERO(r) ONE(Zero, r)
   #define ALU_T(r, c) TWO(AluT, r, c)
   #define ALU_TO_T(r, c) TWO(AluToT, r, c)
   #define ALU_IMMEDIATE(r, c) TWO(AluImmediate, r, c)
   #define ALU8_T(r, c) TWO(Alu8T, r, c)
   #define COMPARE_JUMP(r, c) TWO(CompareJump, r, c)
   #define COMPARE8_JUMP(r) ONE(Compare8Jump, r)
   #define JUMP_IF(r) ONE(JumpIf, r)
   #define PUSH(r) ONE(Push, r)
   #define POP(r) ONE(Pop, r)
   #define INC(r) ONE(Inc, r)
   #define DEC(r) ONE(Dec, r)
   #define SHL(r) ONE(Shl, r)
   #define SHR(r) ONE(Shr, r)
   #define SAR(r) ONE(Sar, r)
   #define NOT(r) ONE(Not, r)
   #define NEGATE(r) ONE(Negate, r)
   #define BYTE_TO_T(r) ONE(ByteToT, r)
   #define T_TO_BYTE(r) ONE(TToByte, r)
   #define SIGN_BYTE(r) ONE(SignByte, r)
   #define SIGN_HALF(r) ONE(SignHalf, r)
   #define HANDLERS() \
      ROWS9(COLUMNS10, LOAD) ROWS9(COLUMNS10, STORE) \
      ROWS4(COLUMNS10, LOAD_BYTE) EACH10(LOAD_BYTE_T) EACH10(LOAD_HALF_T) \
      EACH10(STORE_BYTE_T) ROWS9(COLUMNS10, MOVE) ROWS8(COLUMNS8, LEA) \
      ROWS9(COLUMNS8, INDEX) ROWS9(COLUMNS8, INDEX4) EACH9(MOVE_IMMEDIATE) \
      EACH8(ZERO) ROWS7(COLUMNS8, ALU_T) ROWS7(COLUMNS8, ALU_TO_T) \
      ROWS7(COLUMNS9, ALU_IMMEDIATE) ROWS6(COLUMNS8, ALU8_T)
   static const void *const labels[] =
   {
      HANDLERS()
      &&Compare8, ROWS12(COLUMNS9, COMPARE_JUMP) EACH12(COMPARE8_JUMP)
      EACH12(JUMP_IF) &&JumpAny, &&Jump, &&JumpT, &&Call, &&CallT, &&Return,
      &&Leave, &&LeaveReturn, EACH9(PUSH) &&PushImmediate, &&PushBSD,
      &&PushSD, &&PushBS, EACH8(POP) &&PopDSB, &&PopDS, &&PopSB, &&Frame,
      &&FrameSub, EACH9(INC) EACH9(DEC) EACH8(SHL) EACH8(SHR) EACH8(SAR)
      EACH8(NOT) EACH8(NEGATE) EACH8(BYTE_TO_T) EACH8(T_TO_BYTE)
      EACH8(SIGN_BYTE) EACH8(SIGN_HALF) &&SignEax, &&Repeated, &&StoreFlags,
      &&Nop, &&Stepped, &&Unresolved, &&Checked
   };
   static_assert(sizeof(labels) / sizeof(*labels) == kHandlerCount,
                 "the labels do not match eHandler");
   if (!core)
   {
      m_labels = labels;
      return cCpu::kRunStopped;
   }

   // A return usually goes back to the last call that has not returned yet.
   struct sReturn
   {
      const sOp *op;
      uint32_t eip;
   };
   sReturn returns[64];
   for (unsigned i = 0; i < 64; ++i)
   {
      returns[i].op = &core->m_ops[0];
      returns[i].eip = 0xffffffffu;
   }

   sCpuState *const state = &cpu->State();
   const cMemory::sSlot *const slots = cpu->Memory().Slots();
   uint8_t *const stack = slots[kStackBase >> 28].bytes;
   const sOp *op;
   uint32_t r0, r1, r2, r3, r4, r5, r6, r7;
   uint32_t t = 0, address = 0;
   uint32_t fl = 0, fr = 0;
   unsigned kind = kFlagsStored;
   unsigned depth = 0;
   bool carryKnown = true;
   int32_t budget = instructionLimit < 0x7fffffff ?
      static_cast<int32_t>(instructionLimit) : 0x7fffffff;

   // Goes on at state->eip, with everything in the state.
resume:
   for (;;)
   {
      if (UNLIKELY(core->m_pending))
         core->Compare(cpu, carryKnown);
      if (state->eip == stopAddress)
         return cCpu::kRunStopped;
      op = state->eip < 0xf0000000u ? core->Find(cpu, state->eip) : 0;
      if (op)
         break;
      // A call of the host, or code that cannot be decoded.
      const uint32_t at = state->eip;
      if (!cpu->Step(error))
      {
         state->eip = at;
         return cCpu::kRunFault;
      }
      if (--budget < 0)
         return cCpu::kRunLimit;
   }
   RESTORE();
   DISPATCH();

   // The instruction of op was not finished: cCpu::Step does all of it.
fallback:
   SAVE();
   core->m_pending = false;
   {
      const uint32_t at = core->m_eips[static_cast<size_t>(op - &core->m_ops[0])];
      state->eip = at;
      ++m_statistics.steps;
      if (!cpu->Step(error))
      {
         state->eip = at;
         return cCpu::kRunFault;
      }
   }
   goto resume;

exhausted:
   SAVE();
   state->eip = core->m_eips[static_cast<size_t>(op - &core->m_ops[0])];
   return cCpu::kRunLimit;

   #undef TWO
   #undef ONE
   #undef LOAD
   #define LOAD(r, c) Load_##r##_##c: { const uint32_t where = B##c + op->a; const uint8_t *p; PLACE##c(p, where); R##r = Get32(p); NEXT(); }
   ROWS9(COLUMNS10, LOAD)
   #undef STORE
   #define STORE(r, c) Store_##r##_##c: { const uint32_t where = B##c + op->a; uint8_t *p; PLACE##c(p, where); Put32(p, R##r); NEXT(); }
   ROWS9(COLUMNS10, STORE)
   #undef LOAD_BYTE
   #define LOAD_BYTE(r, c) LoadByte_##r##_##c: { const uint32_t where = B##c + op->a; const uint8_t *p; PLACE##c(p, where); SET_LOW(R##r, *p); NEXT(); }
   ROWS4(COLUMNS10, LOAD_BYTE)
   #undef LOAD_BYTE_T
   #define LOAD_BYTE_T(c) LoadByteT_##c: { const uint32_t where = B##c + op->a; const uint8_t *p; PLACE##c(p, where); t = *p; NEXT(); }
   EACH10(LOAD_BYTE_T)
   #undef LOAD_HALF_T
   #define LOAD_HALF_T(c) LoadHalfT_##c: { const uint32_t where = B##c + op->a; const uint8_t *p; PLACE##c(p, where); t = Get16(p); NEXT(); }
   EACH10(LOAD_HALF_T)
   #undef STORE_BYTE_T
   #define STORE_BYTE_T(c) StoreByteT_##c: { const uint32_t where = B##c + op->a; uint8_t *p; PLACE##c(p, where); *p = static_cast<uint8_t>(t); NEXT(); }
   EACH10(STORE_BYTE_T)

   #undef MOVE
   #define MOVE(r, c) Move_##r##_##c: R##r = S##c; NEXT();
   ROWS9(COLUMNS10, MOVE)
   #undef LEA
   #define LEA(r, c) Lea_##r##_##c: R##r = R##c + op->a; NEXT();
   ROWS8(COLUMNS8, LEA)
   // Row 8 is t elsewhere, here it means that there is no base.
   #undef R8
   #define R8 0u
   #undef INDEX
   #define INDEX(r, c) Index_##r##_##c: address = R##r + R##c + op->a; NEXT();
   ROWS9(COLUMNS8, INDEX)
   #undef INDEX4
   #define INDEX4(r, c) Index4_##r##_##c: address = R##r + (R##c << 2) + op->a; NEXT();
   ROWS9(COLUMNS8, INDEX4)
   #undef R8
   #define R8 t

   #undef MOVE_IMMEDIATE
   #define MOVE_IMMEDIATE(r) MoveImmediate_##r: R##r = op->b; NEXT();
   EACH9(MOVE_IMMEDIATE)
   #undef ZERO
   #define ZERO(r) Zero_##r: R##r = 0; fl = 0; fr = 0; kind = kFlagsSub; NEXT();
   EACH8(ZERO)

   #undef ALU_T
   #define ALU_T(r, c) AluT_##r##_##c: ALU##r(R##c, t)
   ROWS7(COLUMNS8, ALU_T)
   #undef ALU_TO_T
   #define ALU_TO_T(r, c) AluToT_##r##_##c: ALU##r(t, R##c)
   ROWS7(COLUMNS8, ALU_TO_T)
   #undef ALU_IMMEDIATE
   #define ALU_IMMEDIATE(r, c) AluImmediate_##r##_##c: ALU##r(R##c, op->b)
   ROWS7(COLUMNS9, ALU_IMMEDIATE)
   #undef ALU8_T
   #define ALU8_T(r, c) Alu8T_##r##_##c: BYTE_ALU##r(SET_BYTE##c, (BYTE##c << 24), (t << 24))
   ROWS6(COLUMNS8, ALU8_T)

Compare8:
   fl = t << 24;
   fr = op->b;
   kind = kFlagsSub8;
   NEXT();

   #undef COMPARE_JUMP
   #define COMPARE_JUMP(r, c) CompareJump_##r##_##c: fl = R##c; fr = op->b; kind = kFlagsSub; if (IF##r) TAKE(); NEXT();
   ROWS12(COLUMNS9, COMPARE_JUMP)
   #undef COMPARE8_JUMP
   #define COMPARE8_JUMP(r) Compare8Jump_##r: fl = t << 24; fr = op->b; kind = kFlagsSub8; if (IF##r) TAKE(); NEXT();
   EACH12(COMPARE8_JUMP)
   #undef JUMP_IF
   #define JUMP_IF(r) JumpIf_##r: if (UNLIKELY(kind > static_cast<unsigned>(KIND##r))) goto JumpAny; if (IF##r) TAKE(); NEXT();
   EACH12(JUMP_IF)

JumpAny:
   if (Condition(Flags(state->eflags, kind, fl, fr), op->a))
      TAKE();
   NEXT();

Jump:
   TAKE();

JumpT:
   {
      const sOp *const to = core->Find(cpu, t);
      if (UNLIKELY(!to || --budget < 0))
      {
         SAVE();
         state->eip = t;
         goto resume;
      }
      op = to;
      DISPATCH();
   }

Call:
   {
      const uint32_t where = r4 - 4;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, op->a);
      r4 = where;
      ++depth;
      sReturn &back = returns[depth & 63];
      back.op = op + 1;
      back.eip = op->a;
      TAKE();
   }

   // The address called last time is in b.
CallT:
   {
      const uint32_t where = r4 - 4;
      uint8_t *p;
      PLACE_STACK(p, where)
      const sOp *to;
      if (LIKELY(t == op->b))
         to = OSM32_TARGET(op);
      else
      {
         to = t < 0xf0000000u ? core->Find(cpu, t) : 0;
         if (to)
         {
            const uint32_t index = static_cast<uint32_t>(op - &core->m_ops[0]);
            core->m_ops[index].b = t;
            core->Point(index, static_cast<uint32_t>(to - &core->m_ops[0]));
         }
      }
      Put32(p, op->a);
      r4 = where;
      if (UNLIKELY(!to || --budget < 0))
      {
         SAVE();
         state->eip = t;
         goto resume;
      }
      ++depth;
      sReturn &back = returns[depth & 63];
      back.op = op + 1;
      back.eip = op->a;
      op = to;
      DISPATCH();
   }

Return:
   {
      const uint8_t *p;
      PLACE_STACK(p, r4)
      t = Get32(p);
      r4 += 4 + op->a;
   }
returning:
   {
      const sReturn &back = returns[depth & 63];
      --depth;
      if (LIKELY(back.eip == t))
      {
         op = back.op;
         DISPATCH();
      }
      SAVE();
      state->eip = t;
      goto resume;
   }

Leave:
   {
      const uint8_t *p;
      PLACE_STACK(p, r5)
      r4 = r5 + 4;
      r5 = Get32(p);
      NEXT();
   }

LeaveReturn:
   {
      const uint8_t *p;
      PLACE_STACK(p, r5)
      r4 = r5 + 8 + op->a;
      r5 = Get32(p);
      t = Get32(p + 4);
      goto returning;
   }

   #undef PUSH
   #define PUSH(r) Push_##r: { const uint32_t value = R##r, where = r4 - 4; uint8_t *p; PLACE_STACK(p, where) Put32(p, value); r4 = where; NEXT(); }
   EACH9(PUSH)

PushImmediate:
   {
      const uint32_t where = r4 - 4;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, op->b);
      r4 = where;
      NEXT();
   }

PushBSD:
   {
      const uint32_t where = r4 - 12;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, r7);
      Put32(p + 4, r6);
      Put32(p + 8, r3);
      r4 = where;
      NEXT();
   }

PushSD:
   {
      const uint32_t where = r4 - 8;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, r7);
      Put32(p + 4, r6);
      r4 = where;
      NEXT();
   }

PushBS:
   {
      const uint32_t where = r4 - 8;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, r6);
      Put32(p + 4, r3);
      r4 = where;
      NEXT();
   }

   #undef POP
   #define POP(r) Pop_##r: { const uint8_t *p; PLACE_STACK(p, r4) r4 += 4; R##r = Get32(p); NEXT(); }
   EACH8(POP)

PopDSB:
   {
      const uint8_t *p;
      PLACE_STACK(p, r4)
      r7 = Get32(p);
      r6 = Get32(p + 4);
      r3 = Get32(p + 8);
      r4 += 12;
      NEXT();
   }

PopDS:
   {
      const uint8_t *p;
      PLACE_STACK(p, r4)
      r7 = Get32(p);
      r6 = Get32(p + 4);
      r4 += 8;
      NEXT();
   }

PopSB:
   {
      const uint8_t *p;
      PLACE_STACK(p, r4)
      r6 = Get32(p);
      r3 = Get32(p + 4);
      r4 += 8;
      NEXT();
   }

Frame:
   {
      const uint32_t where = r4 - 4;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, r5);
      r4 = where;
      r5 = where;
      NEXT();
   }

FrameSub:
   {
      const uint32_t where = r4 - 4;
      uint8_t *p;
      PLACE_STACK(p, where)
      Put32(p, r5);
      r5 = where;
      fl = where;
      fr = op->b;
      r4 = where - fr;
      kind = kFlagsSub;
      NEXT();
   }

   #undef INC
   #define INC(r) Inc_##r: fl = R##r; fr = 0xffffffffu; R##r = fl + 1; kind = kFlagsInc; NEXT();
   EACH9(INC)
   #undef DEC
   #define DEC(r) Dec_##r: fl = R##r; fr = 1; R##r = fl - 1; kind = kFlagsDec; NEXT();
   EACH9(DEC)

   // The overflow flag only exists for shifts by one.
   #undef SHL
   #define SHL(r) Shl_##r: { const uint32_t n = op->b, carry = (R##r >> (32 - n)) & 1; R##r <<= n; fl = R##r; fr = carry | (n == 1 ? ((fl >> 31) ^ carry) << 1 : 0); kind = kFlagsShift; NEXT(); }
   EACH8(SHL)
   #undef SHR
   #define SHR(r) Shr_##r: { const uint32_t n = op->b, a = R##r; R##r = a >> n; fl = R##r; fr = ((a >> (n - 1)) & 1) | (n == 1 ? (a >> 31) << 1 : 0); kind = kFlagsShift; NEXT(); }
   EACH8(SHR)
   #undef SAR
   #define SAR(r) Sar_##r: { const uint32_t n = op->b, a = R##r; R##r = static_cast<uint32_t>(static_cast<int32_t>(a) >> n); fl = R##r; fr = (a >> (n - 1)) & 1; kind = kFlagsShift; NEXT(); }
   EACH8(SAR)
   #undef NOT
   #define NOT(r) Not_##r: R##r = ~R##r; NEXT();
   EACH8(NOT)
   #undef NEGATE
   #define NEGATE(r) Negate_##r: fl = 0; fr = R##r; R##r = 0 - fr; kind = kFlagsSub; NEXT();
   EACH8(NEGATE)

   #undef BYTE_TO_T
   #define BYTE_TO_T(r) ByteToT_##r: t = BYTE##r; NEXT();
   EACH8(BYTE_TO_T)
   #undef T_TO_BYTE
   #define T_TO_BYTE(r) TToByte_##r: SET_BYTE##r(t); NEXT();
   EACH8(T_TO_BYTE)
   #undef SIGN_BYTE
   #define SIGN_BYTE(r) SignByte_##r: R##r = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(t))); NEXT();
   EACH8(SIGN_BYTE)
   #undef SIGN_HALF
   #define SIGN_HALF(r) SignHalf_##r: R##r = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(t))); NEXT();
   EACH8(SIGN_HALF)

SignEax:
   r2 = static_cast<uint32_t>(static_cast<int32_t>(r0) >> 31);
   NEXT();

Repeated:
   SAVE();
   if (!::Repeat(cpu->Memory(), *state, op->b))
      goto fallback;
   RESTORE();
   NEXT();

StoreFlags:
   state->eflags = Flags(state->eflags, kind, fl, fr);
   kind = kFlagsStored;
   NEXT();

Nop:
   NEXT();

   // The address of the next instruction is in a.
Stepped:
   SAVE();
   {
      const uint32_t at = core->m_eips[static_cast<size_t>(op - &core->m_ops[0])];
      state->eip = at;
      ++m_statistics.steps;
      if (!cpu->Step(error))
      {
         state->eip = at;
         return cCpu::kRunFault;
      }
      if (LIKELY(state->eip == op->a))
      {
         RESTORE();
         NEXT();
      }
   }
   goto resume;

   // The target is in a, the jump that leads here in b.
Unresolved:
   {
      const sOp *const to = core->Resolve(cpu, op->b, op->a);
      if (!to)
      {
         SAVE();
         state->eip = op->a;
         goto resume;
      }
      op = to;
      DISPATCH();
   }

Checked:
   SAVE_REGISTERS();
   state->eflags = Flags(state->eflags, kind, fl, fr);
   state->eip = op->a;
   core->Check(cpu, op->b, kind != kFlagsInc && kind != kFlagsDec);
   NEXT();
}

} // namespace osm32

#endif // OSM32_CORE
