// Runtime interface used by the recompiled 6502 code (gen/cf_gen_*.c) and the generated
// interpreter (gen/cf_interp.c). Both are produced from the same templates in tools/recomp.py.
#pragma once
#include <stdint.h>
#include <stdbool.h>

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#endif

typedef struct Cpu6502 {
  uint8_t a, x, y, s;
  uint8_t n, v, d, i, z, c;  // flags, 0 or 1
  uint16_t pc;
} Cpu6502;

typedef void (*BlockFn)(void);
typedef struct RecompEntry {
  uint32_t key;    // (8 KB PRG bank << 16) | address
  uint16_t ninsn;
  BlockFn fn;
} RecompEntry;

extern const RecompEntry g_recomp_table[];
extern const int g_recomp_count;
extern const char g_recomp_rom_sha1[];

extern Cpu6502 g_cpu;
#define C g_cpu
extern uint8_t g_ram[0x800];
extern uint8_t g_prgram[0x2000];
extern const uint8_t* g_prgmap[4];  // $8000 / $A000 / $C000 / $E000 windows
extern int32_t g_cyc;               // CPU cycles not yet given to the hardware
extern int32_t g_evt;               // leave the block once g_cyc reaches this (interrupt due)
extern uint8_t g_mapChanged;        // set by the mapper when a PRG window changes
extern uint8_t g_cpuJammed;

uint8_t io_read(uint16_t a);
void io_write(uint16_t a, uint8_t v);
void interp_step(void);

// game hooks called from recompiled code and the interpreter (see HOOKS in tools/recomp.py)
void cf_hook_spr_begin(void);
void cf_hook_spr_end(void);
void cf_hook_spr_skip(int path);
void cf_hook_spr_put(void);
void cf_hook_start_lives(void);
void cf_hook_lives_less_one(void);

#define CYC(n) (g_cyc += (n))
#define EVT() (g_cyc >= g_evt)

static inline uint8_t RD(uint16_t a) {
  if (a < 0x2000) return g_ram[a & 0x7ff];
  if (a >= 0x8000) return g_prgmap[(a >> 13) & 3][a & 0x1fff];
  if (a >= 0x6000) return g_prgram[a & 0x1fff];
  return io_read(a);
}
static inline void WR(uint16_t a, uint8_t v) {
  if (a < 0x2000) { g_ram[a & 0x7ff] = v; return; }
  if (a >= 0x6000 && a < 0x8000) { g_prgram[a & 0x1fff] = v; return; }
  io_write(a, v);
}

static inline void ZN(uint8_t v) { C.z = v == 0; C.n = v >> 7; }
static inline void PUSH(uint8_t v) { g_ram[0x100 | C.s] = v; C.s--; }
static inline uint8_t PULL(void) { C.s++; return g_ram[0x100 | C.s]; }
static inline uint8_t GETP(void) {
  return (uint8_t)((C.n << 7) | (C.v << 6) | 0x20 | (C.d << 3) | (C.i << 2) | (C.z << 1) | C.c);
}
static inline void SETP(uint8_t p) {
  C.n = (p >> 7) & 1; C.v = (p >> 6) & 1; C.d = (p >> 3) & 1; C.i = (p >> 2) & 1; C.z = (p >> 1) & 1; C.c = p & 1;
}
// the NES CPU (2A03) has no decimal mode: D is stored but ignored
static inline void ADC(uint8_t m) {
  unsigned s = C.a + m + C.c;
  C.v = ((~(C.a ^ m) & (C.a ^ s)) >> 7) & 1;
  C.c = s > 0xff;
  C.a = (uint8_t)s;
  ZN(C.a);
}
static inline void CMP(uint8_t r, uint8_t m) { C.c = r >= m; ZN((uint8_t)(r - m)); }
static inline void BIT(uint8_t m) { C.z = (C.a & m) == 0; C.n = m >> 7; C.v = (m >> 6) & 1; }
static inline uint8_t ASL8(uint8_t v) { C.c = v >> 7; v <<= 1; ZN(v); return v; }
static inline uint8_t LSR8(uint8_t v) { C.c = v & 1; v >>= 1; ZN(v); return v; }
static inline uint8_t ROL8(uint8_t v) { uint8_t r = (uint8_t)((v << 1) | C.c); C.c = v >> 7; ZN(r); return r; }
static inline uint8_t ROR8(uint8_t v) { uint8_t r = (uint8_t)((v >> 1) | (C.c << 7)); C.c = v & 1; ZN(r); return r; }
static inline uint8_t INC8(uint8_t v) { v++; ZN(v); return v; }
static inline uint8_t DEC8(uint8_t v) { v--; ZN(v); return v; }
