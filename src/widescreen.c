#include <string.h>
#include <limits.h>
#include "nes.h"
#include "widescreen.h"
#include "cpu_rt.h"

#define REF_LINE 168  // a playfield line (below Contra Force's status area)

// everything here is part of save states (and so of rewind), see ws_state_save / ws_state_load
typedef struct WsState {
  // nametable column tracking
  int tag[64];      // world column each nametable ring column holds (INT_MIN = unknown)
  int world;        // world X of the reference line's left edge
  int refScroll;    // that line's scroll position (0..511) in the last frame (-1 = none)
  int capScroll;    // captured this frame
  int assume;       // after loading an old state: trust whatever the nametables hold
  // side sprites, being built / last finished
  WsSprite build[WS_MAX_SIDE_SPR], ready[WS_MAX_SIDE_SPR];
  int nbuild, nready;
  // sprite draw order, being built / last finished
  uint16_t keyBuild[64], keyReady[64];
  int lastObj, seq;
  // what the PPU uses this frame
  WsSprite side[WS_MAX_SIDE_SPR];
  int sideCount;
  uint16_t key[64];
} WsState;
static WsState W;

WsSprite g_wsSide[WS_MAX_SIDE_SPR];
int g_wsSideCount;
bool g_wsNoSide;

// stable sprite priority: the game rotates OAM slots every frame, so overlapping sprites swap
// which one is on top. Each slot the sprite writer fills gets a key (object slot, piece number)
// so that, with flicker removal on, the PPU can draw overlaps in the same order every frame.
uint16_t g_sprKey[64];
int g_sprOrderDir = 0;  // 0: earlier pieces of an object on top (as the game shows most frames), 1: later

static void publish(void) {
  memcpy(g_wsSide, W.side, sizeof(WsSprite) * W.sideCount);
  g_wsSideCount = g_wsNoSide ? 0 : W.sideCount;
  memcpy(g_sprKey, W.key, sizeof(g_sprKey));
}

int ws_state_size(void) { return (int)sizeof(WsState); }
void ws_state_save(uint8_t* out) { memcpy(out, &W, sizeof(W)); }
void ws_state_load(const uint8_t* in) { memcpy(&W, in, sizeof(W)); publish(); }

void ws_assume_loaded(void) { ws_reset(); W.assume = 1; }

void ws_reset(void) {
  memset(&W, 0, sizeof(W));
  for (int i = 0; i < 64; i++) {
    W.tag[i] = INT_MIN;
    W.keyBuild[i] = W.keyReady[i] = W.key[i] = 0xffff;
  }
  W.refScroll = W.capScroll = -1;
  W.lastObj = -1;
  publish();
}

// ------------------------------------------------------------------ sprite writer hooks
void cf_hook_spr_begin(void) {
  W.nbuild = 0;
  for (int i = 0; i < 64; i++) W.keyBuild[i] = 0xffff;
  W.lastObj = -1;
}

void cf_hook_spr_end(void) {
  memcpy(W.ready, W.build, sizeof(WsSprite) * W.nbuild);
  W.nready = W.nbuild;
  memcpy(W.keyReady, W.keyBuild, sizeof(W.keyBuild));
}

// at $D4B9 (STA $0200,X): a sprite goes into OAM slot X/4 for object $08
void cf_hook_spr_put(void) {
  int obj = g_ram[0x08];
  if (obj != W.lastObj) { W.lastObj = obj; W.seq = 0; }
  int seq = W.seq < 255 ? W.seq++ : 255;
  W.keyBuild[(C.x >> 2) & 63] = (uint16_t)(obj << 8 | (g_sprOrderDir ? 255 - seq : seq));
}

// at $D40A / $D430: the sprite just processed is off screen. X = OAM slot (its low X byte is
// already in $0203,X), Y = index of its tile byte in the sprite data at ($02).
void cf_hook_spr_skip(int path) {
  if (W.nbuild >= WS_MAX_SIDE_SPR) return;
  uint16_t ptr = (uint16_t)(g_ram[2] | g_ram[3] << 8);
  uint8_t tile = RD((uint16_t)(ptr + C.y));
  uint8_t yo = RD((uint16_t)(ptr + C.y + 1));
  if (path == 1 && tile >= g_ram[0x1d] && tile < 0xc0) tile = (uint8_t)(tile - g_ram[0x1e]);
  uint8_t lo = g_ram[0x203 + C.x];
  WsSprite* s = &W.build[W.nbuild++];
  s->x = (int16_t)(lo >= 128 ? lo - 256 : lo + 256);  // page -1 (left) or +1 (right)
  s->y = (uint8_t)(yo + g_ram[0x10]);
  s->tile = tile;
  s->attr = g_ram[0x19] ^ g_ram[0x1c];
}

// OAM DMA: the last finished lists become what the PPU shows
void ws_spr_dma(void) {
  memcpy(W.side, W.ready, sizeof(WsSprite) * W.nready);
  W.sideCount = W.nready;
  memcpy(W.key, W.keyReady, sizeof(W.key));
  publish();
}

// ------------------------------------------------------------------ nametable columns
static int floordiv8(int v) { return v >= 0 ? v >> 3 : -((-v + 7) >> 3); }

void ws_note_nt_write(uint16_t a) {
  if (g_m.mmc3.mirror) return;  // horizontal mirroring: only 256 px across, nothing to extend
  int row = (a >> 5) & 31;
  if (row >= 30) return;        // attribute table
  int rc = (((a >> 10) & 1) << 5) | (a & 31);
  int center = floordiv8(W.world + 128);
  // the world column congruent to rc (mod 64) nearest the middle of the screen
  int base = center - 32;
  W.tag[rc] = base + ((rc - base) % 64 + 64) % 64;
}

void ws_line_begin(int y, int scrollX, int ntBase, int coarseY, int ext, uint8_t* valid) {
  (void)ntBase; (void)coarseY;
  if (y == REF_LINE) W.capScroll = scrollX;
  if (!ext) return;
  bool ok = !g_m.mmc3.mirror && W.refScroll >= 0;
  int lineWorld = W.world;
  if (ok) {
    int d = ((scrollX - W.refScroll) % 512 + 512 + 256) % 512 - 256;
    lineWorld += d;
  }
  for (int px = -ext; px < 256 + ext; px++) {
    if (px == 8) px = 256;  // 0..7: the column the game normally hides
    if (px >= 256 + ext) break;
    if (!ok) { valid[px] = 0; continue; }
    int rc = ((scrollX + px) & 511) >> 3;
    valid[px] = W.tag[rc] == floordiv8(lineWorld + px);
  }
}

void ws_frame_end(void) {
  if (W.capScroll >= 0) {
    if (W.refScroll >= 0) {
      int d = ((W.capScroll - W.refScroll) % 512 + 512 + 256) % 512 - 256;
      W.world += d;
    } else {
      W.world = W.capScroll;
      if (W.assume) {
        int center = floordiv8(W.world + 128), base = center - 32;
        for (int rc = 0; rc < 64; rc++) W.tag[rc] = base + ((rc - base) % 64 + 64) % 64;
        W.assume = 0;
      }
    }
    W.refScroll = W.capScroll;
  }
  W.capScroll = -1;
}

#include <stdio.h>
void ws_debug(FILE* f) {
  fprintf(f, "world=%d ref=%d tags:", W.world, W.refScroll);
  for (int i = 0; i < 64; i++) fprintf(f, " %d", W.tag[i] == INT_MIN ? -9999 : W.tag[i]);
  fprintf(f, "\n");
}

// The game's main mode is $20 (0: title and intro, 3: playing); while playing, $44 steps through
// 1-2 (player select), 3 (stage loading), 4 (in the stage). The title, intro and player select
// screens never scroll and the game draws them for the 256 px view only.
bool ws_fill_sides(void) {
  return g_ram[0x20] == 0 || (g_ram[0x20] == 3 && g_ram[0x44] >= 1 && g_ram[0x44] <= 2);
}
