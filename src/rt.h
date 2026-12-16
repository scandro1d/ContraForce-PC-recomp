// Recompiled-game runtime: owns the emulated NES hardware and runs recompiled blocks.
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct RtStats {
  uint64_t blocks, interp;            // totals
  uint32_t frameBlocks, frameInterp;  // last frame
  int newEntries;                     // entry points discovered this session
  long lagFrames;                     // NMIs that found the game still busy with the last frame (slowdown)
} RtStats;

extern RtStats g_rtStats;
extern int g_startLives;      // cheat: lives each character starts with, 1..99 (the game's own is 3)
extern bool g_rtForceInterp;  // debug: interpreter only

bool rt_init(const uint8_t* rom, int size);
void rt_reset(void);
void rt_run_frame(void);                     // runs until the next vblank starts
void rt_set_entries_path(const char* path);  // where discovered entry points are appended
void rt_flush_entries(void);
int rt_save_state(uint8_t** out);            // returns size, *out malloc'd
bool rt_load_state(const uint8_t* data, int size);
