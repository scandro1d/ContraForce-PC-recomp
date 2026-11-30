// Cartridge: iNES loading and the MMC3 (TxROM) mapper.
#include <stdlib.h>
#include <string.h>
#include "nes.h"

static uint8_t* s_prg;
static uint8_t* s_chr;
static int s_prgSize, s_chrSize;
static bool s_chrRam;
int g_nbanks8;
int g_prgBank[4];
const uint8_t* g_prgmap[4];
const uint8_t* g_chrmap[8];

bool cart_load(const uint8_t* d, int size) {
  if (size < 16 || memcmp(d, "NES\x1a", 4) != 0) return false;
  int mapper = (d[6] >> 4) | (d[7] & 0xf0);
  if (mapper != 4) return false;
  int trainer = (d[6] & 4) ? 512 : 0;
  s_prgSize = d[4] * 0x4000;
  s_chrSize = d[5] * 0x2000;
  if (16 + trainer + s_prgSize + s_chrSize > size || s_prgSize == 0) return false;
  s_prg = malloc(s_prgSize);
  memcpy(s_prg, d + 16 + trainer, s_prgSize);
  s_chrRam = s_chrSize == 0;
  if (!s_chrRam) {
    s_chr = malloc(s_chrSize);
    memcpy(s_chr, d + 16 + trainer + s_prgSize, s_chrSize);
  }
  g_nbanks8 = s_prgSize / 0x2000;
  mmc3_reset();
  return true;
}

void mmc3_reset(void) {
  Mmc3* m = &g_m.mmc3;
  memset(m, 0, sizeof(*m));
  m->r[6] = 0; m->r[7] = 1;
  m->r[0] = 0; m->r[1] = 2; m->r[2] = 4; m->r[3] = 5; m->r[4] = 6; m->r[5] = 7;
  mmc3_update_maps();
}

void mmc3_update_maps(void) {
  Mmc3* m = &g_m.mmc3;
  int n = g_nbanks8;
  int b[4];
  if (m->sel & 0x40) { b[0] = n - 2; b[1] = m->r[7]; b[2] = m->r[6]; }
  else { b[0] = m->r[6]; b[1] = m->r[7]; b[2] = n - 2; }
  b[3] = n - 1;
  for (int i = 0; i < 4; i++) {
    int bank = b[i] % n;
    if (g_prgBank[i] != bank || !g_prgmap[i]) g_mapChanged = 1;
    g_prgBank[i] = bank;
    g_prgmap[i] = s_prg + bank * 0x2000;
  }
  uint8_t* chr = s_chrRam ? g_m.ppu.chrram : s_chr;
  int nc = s_chrRam ? 8 : s_chrSize / 0x400;
  int c[8];
  if (!(m->sel & 0x80)) {
    c[0] = m->r[0] & 0xfe; c[1] = m->r[0] | 1; c[2] = m->r[1] & 0xfe; c[3] = m->r[1] | 1;
    c[4] = m->r[2]; c[5] = m->r[3]; c[6] = m->r[4]; c[7] = m->r[5];
  } else {
    c[0] = m->r[2]; c[1] = m->r[3]; c[2] = m->r[4]; c[3] = m->r[5];
    c[4] = m->r[0] & 0xfe; c[5] = m->r[0] | 1; c[6] = m->r[1] & 0xfe; c[7] = m->r[1] | 1;
  }
  for (int i = 0; i < 8; i++) g_chrmap[i] = chr + (s_chrRam ? i : (c[i] % nc)) * 0x400;
}

void mmc3_write(uint16_t a, uint8_t v) {
  Mmc3* m = &g_m.mmc3;
  switch (a & 0xe001) {
    case 0x8000: m->sel = v; mmc3_update_maps(); break;
    case 0x8001: m->r[m->sel & 7] = v; mmc3_update_maps(); break;
    case 0xa000: m->mirror = v & 1; break;
    case 0xa001: m->ramProt = v; break;
    case 0xc000: m->irqLatch = v; break;
    case 0xc001: m->irqCounter = 0; m->irqReload = 1; break;
    case 0xe000: m->irqEnabled = 0; m->irqPending = 0; break;
    case 0xe001: m->irqEnabled = 1; break;
  }
}

// one rising edge of PPU A12 (once per rendered scanline)
void mmc3_clock_irq(void) {
  Mmc3* m = &g_m.mmc3;
  if (m->irqCounter == 0 || m->irqReload) {
    m->irqCounter = m->irqLatch;
    m->irqReload = 0;
  } else {
    m->irqCounter--;
  }
  if (m->irqCounter == 0 && m->irqEnabled) m->irqPending = 1;
}
