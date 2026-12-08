// Widescreen support: decides which nametable columns outside the original 256 px view hold
// the right part of the level. Every nametable tile write is tagged with the level ("world")
// column it belongs to; a side column is drawn only when its tag matches the column the
// wider view expects there. Columns the game has not loaded yet are left as backdrop.
#pragma once
#include <stdint.h>
#include <stdbool.h>
void ws_reset(void);
void ws_assume_loaded(void);  // after loading a state that has no widescreen data (old version)
void ws_note_nt_write(uint16_t addr);
void ws_line_begin(int y, int scrollX, int ntBase, int coarseY, int ext, uint8_t* valid);
void ws_frame_end(void);
// The title, the intro scenes and the player select screen are drawn for 256 px only. On those
// screens the side areas continue the picture's edges instead of showing the backdrop.
bool ws_fill_sides(void);

// Sprites the game drops because their 9-bit screen X lies outside 0..255. The game's sprite
// writer is hooked; the dropped sprites are kept here and drawn in the side areas.
typedef struct WsSprite { int16_t x; uint8_t y, tile, attr; } WsSprite;
#define WS_MAX_SIDE_SPR 128
extern WsSprite g_wsSide[WS_MAX_SIDE_SPR];  // shown this frame
extern int g_wsSideCount;
extern bool g_wsNoSide;  // test switch: never show side sprites
void ws_spr_dma(void);
extern uint16_t g_sprKey[64];  // per OAM slot: draw-order key (lower = on top), 0xffff = unknown
extern int g_sprOrderDir;  // OAM DMA: the last finished list becomes visible

// widescreen / sprite-order tracking saved with each save state (and rewind step)
int ws_state_size(void);
void ws_state_save(uint8_t* out);
void ws_state_load(const uint8_t* in);
