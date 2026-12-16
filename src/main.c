// Contra Force Recomp - frontend: window, display modes, frame pacing, audio, input, menu,
// save states, screenshots and a headless test mode.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <SDL.h>
#include <SDL_opengl.h>
#include "rt.h"
#include "widescreen.h"
#include "nes.h"
#include "config.h"
#include "video.h"
#include "menu.h"
#include "input_map.h"
#include "viewer.h"

#define APP_NAME "Contra Force Recomp"
static const double kFrameRate = 60.0988;   // NTSC NES
static const double kCpuHz = 1789773.0;
#define VIS_Y0 8                             // visible picture: lines 8..231 (what a TV shows)
#define VIS_H 224
static char s_base[1024];
static SDL_Window* s_win;
static SDL_AudioDeviceID s_audio;
static int s_audioRate = 48000, s_audioTargetMs = 45;

static void path_join(char* out, size_t n, const char* name) { snprintf(out, n, "%s%s", s_base, name); }

// ------------------------------------------------------------------ SHA-1 (ROM check)
typedef struct { uint32_t h[5]; } Sha1;
static uint32_t rol(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
static void sha1_block(Sha1* s, const uint8_t* p) {
  uint32_t w[80];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
  for (int i = 0; i < 80; i++) {
    uint32_t f, k;
    if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
    else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
    else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
    else { f = b ^ c ^ d; k = 0xCA62C1D6; }
    uint32_t t = rol(a, 5) + f + e + k + w[i];
    e = d; d = c; c = rol(b, 30); b = a; a = t;
  }
  s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void sha1_hex(const uint8_t* data, size_t len, char out[41]) {
  Sha1 s = {{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}};
  size_t i = 0;
  for (; i + 64 <= len; i += 64) sha1_block(&s, data + i);
  uint8_t tail[128] = {0};
  size_t r = len - i;
  memcpy(tail, data + i, r);
  tail[r] = 0x80;
  size_t tl = r + 1 + 8 <= 64 ? 64 : 128;
  uint64_t bits = (uint64_t)len * 8;
  for (int k = 0; k < 8; k++) tail[tl - 1 - k] = (uint8_t)(bits >> (8 * k));
  sha1_block(&s, tail);
  if (tl == 128) sha1_block(&s, tail + 64);
  for (int k = 0; k < 5; k++) sprintf(out + k * 8, "%08x", s.h[k]);
}

// ------------------------------------------------------------------ ROM loading
static uint8_t* read_file(const char* path, int* size) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* d = malloc(n > 0 ? n : 1);
  if (fread(d, 1, n, f) != (size_t)n) { free(d); fclose(f); return NULL; }
  fclose(f);
  *size = (int)n;
  return d;
}

static bool pick_rom(char* out, int n) {
  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(ofn));
  out[0] = 0;
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFilter = "NES ROM (*.nes)\0*.nes\0All files\0*.*\0";
  ofn.lpstrFile = out;
  ofn.nMaxFile = n;
  ofn.lpstrTitle = "Select your Contra Force (USA) NES ROM";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  return GetOpenFileNameA(&ofn) != 0;
}

static bool s_noDialogs;  // test runs: never show the ROM picker or message boxes

static uint8_t* load_rom(int argc, char** argv, int* size) {
  const char* cands[4];
  int nc = 0;
  char def1[1100], def2[1100];
  if (argc > 1 && strncmp(argv[1], "--", 2) != 0) cands[nc++] = argv[1];
  if (g_set.romPath[0]) cands[nc++] = g_set.romPath;
  path_join(def1, sizeof(def1), "Contra Force (USA).nes");
  path_join(def2, sizeof(def2), "contraforce.nes");
  cands[nc++] = def1;
  cands[nc++] = def2;
  for (int attempt = 0; attempt < 2; attempt++) {
    for (int i = 0; i < nc; i++) {
      uint8_t* d = read_file(cands[i], size);
      if (!d) continue;
      char hex[41];
      sha1_hex(d, *size, hex);
      if (strcmp(hex, g_recomp_rom_sha1) != 0) {
        char msg[1400];
        snprintf(msg, sizeof(msg), "%s\nis not the ROM this build was made from.\n\nExpected SHA-1 %s\nGot %s",
                 cands[i], g_recomp_rom_sha1, hex);
        if (!s_noDialogs) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, APP_NAME, msg, NULL);
        else fprintf(stderr, "%s\n", msg);
        free(d);
        continue;
      }
      if (cands[i] != g_set.romPath) snprintf(g_set.romPath, sizeof(g_set.romPath), "%s", cands[i]);
      return d;
    }
    static char picked[1024];
    if (s_noDialogs) { fprintf(stderr, "ROM not found (pass its path as the first argument)\n"); return NULL; }
    if (!pick_rom(picked, sizeof(picked))) return NULL;
    cands[0] = picked;
    nc = 1;
  }
  return NULL;
}

// ------------------------------------------------------------------ helpers
static void apply_enhancements(void) {
  g_ppuEnh.ext = video_ext_for_mode(g_set.widescreen, g_set.aspect);
  g_ppuEnh.noSpriteLimit = g_set.noSpriteLimit != 0;
  g_overclockLines = settings_overclock_lines(g_set.overclock);
  g_startLives = g_startLivesChoices[g_set.startLives];
}

static void save_state(void) {
  char p[1100];
  path_join(p, sizeof(p), "contraforce.state");
  uint8_t* d;
  int n = rt_save_state(&d);
  FILE* f = fopen(p, "wb");
  if (f) { fwrite(d, 1, n, f); fclose(f); menu_toast("State saved"); }
  else menu_toast("Could not write save state");
  free(d);
}

static void load_state(void) {
  char p[1100];
  path_join(p, sizeof(p), "contraforce.state");
  int n;
  uint8_t* d = read_file(p, &n);
  if (!d) { menu_toast("No save state yet"); return; }
  menu_toast(rt_load_state(d, n) ? "State loaded" : "Save state is from another version");
  free(d);
}

static void save_frame_bmp(const char* path, int ext) {
  SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(g_fb + VIS_Y0 * PPU_FB_W + (PPU_MAX_EXT - ext), 256 + 2 * ext,
                                                       VIS_H, 32, PPU_FB_W * 4, SDL_PIXELFORMAT_XRGB8888);
  if (s) { SDL_SaveBMP(s, path); SDL_FreeSurface(s); }
}

static void screenshot(int ext) {
  char dir[1100], p[1200];
  path_join(dir, sizeof(dir), "screenshots");
  CreateDirectoryA(dir, NULL);
  time_t t = time(NULL);
  struct tm* tm = localtime(&t);
  snprintf(p, sizeof(p), "%s\\contraforce_%04d%02d%02d_%02d%02d%02d.bmp", dir, tm->tm_year + 1900, tm->tm_mon + 1,
           tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec);
  save_frame_bmp(p, ext);
  menu_toast("Screenshot saved");
}

static void window_size_for_scale(int scale, int* w, int* h) {
  int ext = video_ext_for_mode(g_set.widescreen, g_set.aspect);
  double par = g_set.aspect == ASPECT_SQUARE ? 1.0 : 8.0 / 7.0;
  *h = VIS_H * scale;
  *w = (int)((256 + 2 * ext) * par * scale + 0.5);
  if (g_set.widescreen == WS_STRETCH || g_set.widescreen == WS_ZOOM) *w = (int)(*h * 16.0 / 9.0 + 0.5);
}

static int display_refresh(void) {
  SDL_DisplayMode m;
  if (SDL_GetWindowDisplayMode(s_win, &m) == 0 && m.refresh_rate > 0 && (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN) &&
      !((SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP))
    return m.refresh_rate;
  int idx = SDL_GetWindowDisplayIndex(s_win);
  if (SDL_GetCurrentDisplayMode(idx < 0 ? 0 : idx, &m) == 0 && m.refresh_rate > 0) return m.refresh_rate;
  return 60;
}

// fullscreen / windowed, borderless or exclusive with a chosen resolution + refresh rate
static void apply_fullscreen(void) {
  if (!g_set.fullscreen) { SDL_SetWindowFullscreen(s_win, 0); return; }
  if (g_set.fsMode == FS_BORDERLESS) { SDL_SetWindowFullscreen(s_win, SDL_WINDOW_FULLSCREEN_DESKTOP); return; }
  static const int resW[RES_MODES] = {0, 1920, 2560, 3840}, resH[RES_MODES] = {0, 1080, 1440, 2160};
  static const int rates[RATE_MODES] = {0, 60, 120, 144, 240};
  int idx = SDL_GetWindowDisplayIndex(s_win);
  if (idx < 0) idx = 0;
  SDL_DisplayMode desk, want, got;
  SDL_GetDesktopDisplayMode(idx, &desk);
  want = desk;
  if (resW[g_set.fsResolution]) { want.w = resW[g_set.fsResolution]; want.h = resH[g_set.fsResolution]; }
  if (rates[g_set.refreshRate]) want.refresh_rate = rates[g_set.refreshRate];
  if (!SDL_GetClosestDisplayMode(idx, &want, &got)) got = desk;
  SDL_SetWindowFullscreen(s_win, 0);
  SDL_SetWindowDisplayMode(s_win, &got);
  SDL_SetWindowFullscreen(s_win, SDL_WINDOW_FULLSCREEN);
  if (got.w != want.w || got.h != want.h || (want.refresh_rate && got.refresh_rate != want.refresh_rate))
    menu_toast("Display mode %dx%d %d Hz (closest supported)", got.w, got.h, got.refresh_rate);
}

extern uint8_t g_ram[0x800];   // the NES work RAM (cpu_rt.h)
static void menu_sfx_render(void);
static void open_audio(void) {
  if (s_audio) { SDL_CloseAudioDevice(s_audio); s_audio = 0; }
  static const int targetMs[LAT_MODES] = {25, 45, 90}, bufSamples[LAT_MODES] = {256, 512, 1024};
  SDL_AudioSpec want = {0}, have;
  want.freq = settings_sample_rate(g_set.sampleRate);
  want.format = AUDIO_S16SYS;
  want.channels = 2;
  want.samples = (Uint16)(bufSamples[g_set.latency] * (want.freq > 48000 ? 2 : 1));
  s_audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
  s_audioRate = s_audio ? have.freq : want.freq;
  s_audioTargetMs = targetMs[g_set.latency];
  g_apuCyclesPerSample = kCpuHz / s_audioRate;
  if (s_audio) SDL_PauseAudioDevice(s_audio, 0);
  menu_sfx_render();
}

// ------------------------------------------------------------------ one emulated frame
static int16_t s_mono[8192];
static int16_t s_stereo[16384];
static int s_lastExt;
static uint32_t s_inputFrame;

// ------------------------------------------------------------------ menu select sound
// Selecting a menu item plays the game's own sound $62, the one heard when a commando is picked on
// the player select screen. It is recorded from a fresh power-on: the game queues sounds in a
// 16-entry ring at $0390 (write index $0362, routine $FECA) and the intro before the title music
// is silent, so the effect is recorded on its own. The game's state is put back afterwards.
#define MENU_SFX_ID 0x62
#define MENU_SFX_AT 200   // frames after power-on: the sound driver is running, nothing is playing
static int16_t* s_menuSfx;
static int s_menuSfxLen, s_menuSfxPos;

static void menu_sfx_render(void) {
  free(s_menuSfx);
  s_menuSfx = NULL;
  s_menuSfxLen = s_menuSfxPos = 0;
  uint8_t* saved = NULL;
  int savedLen = rt_save_state(&saved);
  double cps = g_apuCyclesPerSample;
  uint8_t pad0 = g_padState[0], pad1 = g_padState[1];
  g_apuCyclesPerSample = kCpuHz / s_audioRate;
  g_padState[0] = g_padState[1] = 0;
  apu_take_samples(s_mono, 8192);   // drop the game's own samples not yet played
  rt_reset();
  for (int f = 0; f < MENU_SFX_AT; f++) { rt_run_frame(); apu_take_samples(s_mono, 8192); }
  g_ram[0x390 + (g_ram[0x362] & 15)] = MENU_SFX_ID;
  g_ram[0x362] = (uint8_t)((g_ram[0x362] + 1) & 15);
  int cap = s_audioRate * 2, len = 0;
  int16_t* buf = malloc((size_t)cap * 2);
  for (int f = 0; f < 120 && buf && len < cap; f++) {
    rt_run_frame();
    int k = apu_take_samples(s_mono, 8192);
    if (k > cap - len) k = cap - len;
    memcpy(buf + len, s_mono, (size_t)k * 2);
    len += k;
  }
  rt_load_state(saved, savedLen);
  free(saved);
  apu_take_samples(s_mono, 8192);
  g_apuCyclesPerSample = cps;
  g_padState[0] = pad0;
  g_padState[1] = pad1;
  if (!buf) return;
  // trim the silence before and after; the last 5 ms fade out
  int a = 0, b = len;
  while (a < len && abs(buf[a]) < 48) a++;
  while (b > a && abs(buf[b - 1]) < 48) b--;
  int fade = s_audioRate / 200;
  for (int i = 0; i < fade && b - 1 - i >= a; i++) buf[b - 1 - i] = (int16_t)(buf[b - 1 - i] * i / fade);
  if (b > a) {
    memmove(buf, buf + a, (size_t)(b - a) * 2);
    s_menuSfx = buf;
    s_menuSfxLen = s_menuSfxPos = b - a;   // nothing playing yet
  } else {
    free(buf);
  }
}

// called by the menu: starts the sound (again) from its beginning
static void menu_sound(void) {
  if (s_menuSfx && g_set.audio) s_menuSfxPos = 0;
}

// adds what is left of the sound to n game samples
static void menu_sfx_mix(int16_t* s, int n) {
  for (int i = 0; i < n && s_menuSfxPos < s_menuSfxLen; i++) {
    int v = s[i] + s_menuSfx[s_menuSfxPos++];
    s[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
  }
}

// while the game is paused (menu, 3D viewer) the sound is fed to the device on its own
static void menu_sfx_feed_paused(void) {
  if (!s_audio || s_menuSfxPos >= s_menuSfxLen) return;
  int queued = (int)(SDL_GetQueuedAudioSize(s_audio) / 4);
  int want = s_audioRate * s_audioTargetMs / 1000 * 2 - queued;
  if (want <= 0) return;
  if (want > 4096) want = 4096;
  static int16_t m[4096];
  memset(m, 0, (size_t)want * 2);
  menu_sfx_mix(m, want);
  int vol = g_set.volume;
  for (int i = 0; i < want; i++) s_stereo[i * 2] = s_stereo[i * 2 + 1] = (int16_t)(m[i] * vol / 100);
  SDL_QueueAudio(s_audio, s_stereo, want * 4);
}

static void run_game_frame(bool withAudio) {
  apply_enhancements();
  s_inputFrame++;
  bool menu = menu_is_open();
  g_padState[0] = menu ? 0 : pad_nes_buttons(0, s_inputFrame);
  g_padState[1] = menu ? 0 : pad_nes_buttons(1, s_inputFrame);
  // audio rate control: keep the queue near the latency target
  int queued = s_audio ? (int)(SDL_GetQueuedAudioSize(s_audio) / 4) : 0;
  int target = s_audioRate * s_audioTargetMs / 1000;
  double adj = s_audio ? (double)(target - queued) / target * 0.005 : 0;
  if (adj > 0.005) adj = 0.005;
  if (adj < -0.005) adj = -0.005;
  g_apuCyclesPerSample = kCpuHz / (s_audioRate * (1.0 + adj));
  rt_run_frame();
  int n = apu_take_samples(s_mono, 8192);
  if (withAudio) menu_sfx_mix(s_mono, n);
  if (s_audio && withAudio && g_set.audio && queued < target * 4) {
    int vol = g_set.volume;
    for (int i = 0; i < n; i++) {
      int16_t v = (int16_t)(s_mono[i] * vol / 100);
      s_stereo[i * 2] = s_stereo[i * 2 + 1] = v;
    }
    SDL_QueueAudio(s_audio, s_stereo, n * 4);
  }
  s_lastExt = g_ppuEnh.ext;
  video_upload_frame(g_fb + VIS_Y0 * PPU_FB_W, PPU_FB_W, PPU_MAX_EXT - s_lastExt, 256 + 2 * s_lastExt, VIS_H);
}

// ------------------------------------------------------------------ rewind
// a save state before every frame, kept for the last 20 seconds (about 30 MB)
#define REWIND_SLOTS 1200
#define REWIND_SPEED 2  // frames stepped back per frame shown
static uint8_t* s_rw;
static int s_rwSize, s_rwHead, s_rwCount;

static void rewind_clear(void) { s_rwHead = s_rwCount = 0; }

static void rewind_push(void) {
  uint8_t* d;
  int n = rt_save_state(&d);
  if (!s_rw || n != s_rwSize) {
    free(s_rw);
    s_rwSize = n;
    s_rw = malloc((size_t)n * REWIND_SLOTS);
    rewind_clear();
  }
  if (s_rw) {
    memcpy(s_rw + (size_t)s_rwHead * s_rwSize, d, n);
    s_rwHead = (s_rwHead + 1) % REWIND_SLOTS;
    if (s_rwCount < REWIND_SLOTS) s_rwCount++;
  }
  free(d);
}

// go back REWIND_SPEED frames and show that frame (it is run again from its saved state,
// silently); false once the buffer is used up
static void rewind_run_default(void) { run_game_frame(false); }
static void (*s_rewindRun)(void) = rewind_run_default;  // test mode swaps in a headless runner

static bool rewind_step(void) {
  if (!s_rwCount) return false;
  int k = REWIND_SPEED + 1;  // +1: running the shown frame moves forward one again
  if (k > s_rwCount) k = s_rwCount;
  s_rwHead = (s_rwHead - k + REWIND_SLOTS) % REWIND_SLOTS;
  rt_load_state(s_rw + (size_t)s_rwHead * s_rwSize, s_rwSize);
  // the state just loaded stays in the buffer: it is the one before the frame run now
  s_rwHead = (s_rwHead + 1) % REWIND_SLOTS;
  s_rwCount -= k - 1;
  s_rewindRun();
  return true;
}

static bool s_rewinding;

// one game frame: forward (remembered for rewind) or, while rewind is held, backward
static void game_tick(void) {
  if (s_rewinding) { rewind_step(); return; }
  rewind_push();
  run_game_frame(true);
}

// ------------------------------------------------------------------ test mode
// ContraForce.exe --test --frames=N --dump=f1,f2 --press=Start@100+5,A@300+2 --ws=MODE --oc=N
//   --nolimit / --limit --out=prefix --render=WxH --menu=Key,Key   (writes <prefix>_*.bmp, _log.txt)
static uint8_t press_bits(const char* press, int f, int player) {
  uint8_t btn = 0;
  const char* p = press;
  while (*p) {
    char name[16] = {0};
    int at = 0, len = 1, k = 0, pl = 0;
    if (p[0] == '2' && p[1] == ':') { pl = 1; p += 2; }
    while (*p && *p != '@' && *p != ',' && k < 15) name[k++] = *p++;
    if (*p == '@') { p++; at = atoi(p); while (*p >= '0' && *p <= '9') p++; }
    if (*p == '+') { p++; len = atoi(p); while (*p >= '0' && *p <= '9') p++; }
    if (*p == ',') p++;
    static const char* const nm[8] = {"A", "B", "Select", "Start", "Up", "Down", "Left", "Right"};
    for (int b = 0; b < 8; b++)
      if (pl == player && !SDL_strcasecmp(name, nm[b]) && f >= at && f < at + len) btn |= 1 << b;
  }
  return btn;
}

// test mode: the frame replayed while rewinding gets that frame's scripted input
static const char* s_testPress = "";
static int s_testDropped;  // frames that fell out of the rewind buffer
static void test_rewind_run(void) {
  int f = s_rwCount + s_testDropped;  // the frame being replayed
  g_padState[0] = press_bits(s_testPress, f, 0);
  g_padState[1] = press_bits(s_testPress, f, 1);
  rt_run_frame();
  apu_take_samples(s_mono, 8192);
}

static int run_test(int argc, char** argv) {
  int frames = 600;
  const char* dumps = "";
  const char* press = "";
  int rewindAt = 0, rewindSteps = 0;  // --rewind=F:N: after frame F, rewind N steps, dump <out>_rewind.bmp
  char out[1100];
  path_join(out, sizeof(out), "test");
  for (int i = 1; i < argc; i++) {
    const char* a = argv[i];
    if (!strncmp(a, "--frames=", 9)) frames = atoi(a + 9);
    else if (!strncmp(a, "--dump=", 7)) dumps = a + 7;
    else if (!strncmp(a, "--press=", 8)) press = a + 8;
    else if (!strncmp(a, "--ws=", 5)) g_set.widescreen = atoi(a + 5);
    else if (!strncmp(a, "--oc=", 5)) g_set.overclock = atoi(a + 5);
    else if (!strncmp(a, "--lives=", 8)) {
      for (int k = 0; k < LIVES_CHOICES; k++) if (g_startLivesChoices[k] == atoi(a + 8)) g_set.startLives = k;
    }
    else if (!strcmp(a, "--nolimit")) g_set.noSpriteLimit = 1;
    else if (!strcmp(a, "--limit")) g_set.noSpriteLimit = 0;
    else if (!strcmp(a, "--interp")) g_rtForceInterp = true;
    else if (!strcmp(a, "--noside")) g_wsNoSide = true;
    else if (!strncmp(a, "--sprdir=", 9)) g_sprOrderDir = atoi(a + 9);
    else if (!strncmp(a, "--rewind=", 9)) sscanf(a + 9, "%d:%d", &rewindAt, &rewindSteps);
    else if (!strncmp(a, "--load=", 7)) {
      int n;
      uint8_t* d = read_file(a + 7, &n);
      if (d) { rt_load_state(d, n); free(d); }
    }
    else if (!strncmp(a, "--out=", 6)) snprintf(out, sizeof(out), "%s", a + 6);
  }
  g_videoHeadless = true;
  char logp[1200];
  snprintf(logp, sizeof(logp), "%s_log.txt", out);
  FILE* log = fopen(logp, "w");
  FILE* wav = NULL;
  long wavSamples = 0;
  for (int i = 1; i < argc; i++)
    if (!strcmp(argv[i], "--wav")) {
      char wp[1200];
      snprintf(wp, sizeof(wp), "%s.wav", out);
      wav = fopen(wp, "wb");
      static const uint8_t hdr[44] = {0};
      if (wav) fwrite(hdr, 1, 44, wav);
    }
  g_apuCyclesPerSample = kCpuHz / 48000.0;
  Uint64 t0 = SDL_GetPerformanceCounter();
  long lagFrames = 0;
  s_testPress = press;
  s_rewindRun = test_rewind_run;
  for (int f = 1; f <= frames; f++) {
    if (rewindAt) rewind_push();
    g_padState[0] = press_bits(press, f, 0);
    g_padState[1] = press_bits(press, f, 1);
    apply_enhancements();
    rt_run_frame();
    int n = apu_take_samples(s_mono, 8192);
    if (wav) {
      for (int i = 0; i < n; i++) s_stereo[i * 2] = s_stereo[i * 2 + 1] = s_mono[i];
      fwrite(s_stereo, 4, n, wav);
      wavSamples += n;
    }
    lagFrames = g_rtStats.lagFrames;
    bool dump = false;
    for (const char* d = dumps; *d;) {
      if (atoi(d) == f) dump = true;
      while (*d && *d != ',') d++;
      if (*d == ',') d++;
    }
    if (dump) {
      char p2[1200];
      snprintf(p2, sizeof(p2), "%s_%04d.bmp", out, f);
      save_frame_bmp(p2, g_ppuEnh.ext);
      { extern void ws_debug(FILE*); if (log) ws_debug(log); }
      if (log) {
        fprintf(log, "oam:");
        for (int i = 0; i < 64; i++)
          if (g_m.ppu.oam[i * 4] < 0xef)
            fprintf(log, " %d:%d,%02X,%02X,%d", i, g_m.ppu.oam[i * 4], g_m.ppu.oam[i * 4 + 1], g_m.ppu.oam[i * 4 + 2], g_m.ppu.oam[i * 4 + 3]);
        fprintf(log, "\n");
      }
      if (log) fprintf(log, "frame %d: pc=%04X blocks=%u interp=%u totalBlocks=%llu totalInterp=%llu new=%d lag=%ld scroll=%d mirror=%d side=%d\n", f,
                       g_cpu.pc, g_rtStats.frameBlocks, g_rtStats.frameInterp, (unsigned long long)g_rtStats.blocks,
                       (unsigned long long)g_rtStats.interp, g_rtStats.newEntries, lagFrames, g_m.ppu.t & 0x41f, g_m.mmc3.mirror, g_wsSideCount);
    }
    for (int i = 1; i < argc; i++)
      if (!strncmp(argv[i], "--save=", 7) && atoi(argv[i] + 7) == f) {
        const char* c = strchr(argv[i] + 7, ':');
        uint8_t* d;
        int n2 = rt_save_state(&d);
        FILE* sf = c ? fopen(c + 1, "wb") : NULL;
        if (sf) { fwrite(d, 1, n2, sf); fclose(sf); }
        free(d);
      }
    if (rewindAt && f == rewindAt) {
      s_testDropped = f - s_rwCount;
      for (int k = 0; k < rewindSteps; k++) rewind_step();
      char p2[1200];
      snprintf(p2, sizeof(p2), "%s_rewind.bmp", out);
      save_frame_bmp(p2, g_ppuEnh.ext);
      // keep playing from the rewound point: the next frame forward is the one after the shown frame
      f = s_rwCount + s_testDropped;
      if (log) fprintf(log, "rewound to frame %d\n", f);
      rewindAt = -1;  // once
    }
  }
  double secs = (SDL_GetPerformanceCounter() - t0) / (double)SDL_GetPerformanceFrequency();
  // --render=WxH: render the last frame through every screen effect with OpenGL (hidden window)
  for (int i = 1; i < argc; i++) {
    int rw, rh;
    if (sscanf(argv[i], "--render=%dx%d", &rw, &rh) != 2) continue;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window* w = SDL_CreateWindow("test", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext ctx = w ? SDL_GL_CreateContext(w) : NULL;
    if (!ctx || !video_init(w)) { if (log) fprintf(log, "GL init failed: %s\n", SDL_GetError()); break; }
    int ext = g_ppuEnh.ext;
    video_upload_frame(g_fb + VIS_Y0 * PPU_FB_W, PPU_FB_W, PPU_MAX_EXT - ext, 256 + 2 * ext, VIS_H);
    uint32_t* px = malloc((size_t)rw * rh * 4);
    for (int sh = 0; sh < SH_MODES; sh++) {
      g_set.shader = sh;
      g_set.curvature = sh == SH_CRT_SHADOW ? 60 : 0;
      bool ok = video_render_offscreen(rw, rh, px);
      char p2[1200];
      snprintf(p2, sizeof(p2), "%s_shader%d.bmp", out, sh);
      SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(px, rw, rh, 32, rw * 4, SDL_PIXELFORMAT_XRGB8888);
      if (s) { SDL_SaveBMP(s, p2); SDL_FreeSurface(s); }
      if (log) fprintf(log, "render shader %d: %s\n", sh, ok ? "ok" : "GL error");
    }
    free(px);
    break;
  }
  // --view=SPEC: render the 3D viewer (box|cart|manual[:LEAVESx100][@yaw,pitch,zoom][#]) into <out>_view.bmp at
  // --viewsize=WxH (default 1600x900) with a hidden OpenGL window
  for (int i = 1; i < argc; i++) {
    if (strncmp(argv[i], "--view=", 7)) continue;
    int vw = 1600, vh = 900;
    for (int j = 1; j < argc; j++) sscanf(argv[j], "--viewsize=%dx%d", &vw, &vh);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window* w = SDL_CreateWindow("test", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext ctx = w ? SDL_GL_CreateContext(w) : NULL;
    if (!ctx || !video_init(w)) { if (log) fprintf(log, "GL init failed: %s%c", SDL_GetError(), 10); break; }
    viewer_init(NULL, s_base);
    if (!viewer_debug_open(argv[i] + 7)) { if (log) fprintf(log, "bad --view spec%c", 10); break; }
    char p2[1200];
    snprintf(p2, sizeof(p2), "%s_view.bmp", out);
    double ms = 0;
    bool ok = viewer_render_to_bmp(vw, vh, p2, &ms);
    if (log) fprintf(log, "view %s: %s, first frame (with loading) %.0f ms%c", argv[i] + 7, ok ? "ok" : "GL error", ms, 10);
    viewer_close();
    break;
  }
  // --menusfx: record the menu's select sound into <out>_menusfx.wav (48 kHz mono)
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--menusfx")) continue;
    uint8_t *before, *after;
    int nb = rt_save_state(&before);
    menu_sfx_render();
    int na = rt_save_state(&after);
    if (log) fprintf(log, "menu sound: %d samples (%.2f s), game state %s%c", s_menuSfxLen, s_menuSfxLen / 48000.0,
                     na == nb && !memcmp(before, after, nb) ? "unchanged" : "CHANGED", 10);
    free(before);
    free(after);
    char p2[1200];
    snprintf(p2, sizeof(p2), "%s_menusfx.wav", out);
    FILE* f = fopen(p2, "wb");
    if (f) {
      uint32_t data = (uint32_t)s_menuSfxLen * 2, riff = data + 36, sr = 48000, br = 96000, fmt = 16;
      uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
      fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
      fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
      fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
      if (s_menuSfx) fwrite(s_menuSfx, 2, (size_t)s_menuSfxLen, f);
      fclose(f);
    }
  }
  // --notice: save the overlay canvas with the start-up hint to <out>_notice.bmp
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--notice")) continue;
    menu_notice(7000, "Press F2 or L3 + R3 for settings");
    int w, h;
    const uint32_t* cv = menu_render(&w, &h);
    char p2[1200];
    snprintf(p2, sizeof(p2), "%s_notice.bmp", out);
    SDL_Surface* s = cv ? SDL_CreateRGBSurfaceWithFormatFrom((void*)cv, w, h, 32, w * 4, SDL_PIXELFORMAT_ABGR8888) : NULL;
    if (s) { SDL_SaveBMP(s, p2); SDL_FreeSurface(s); }
  }
  // --menu=Key,Key,...: open the menu, replay key presses (SDL key names, or Pad:a gamepad
  // buttons), save the menu canvas after each step and log the resulting action
  for (int i = 1; i < argc; i++) {
    if (strncmp(argv[i], "--menu=", 7)) continue;
    menu_open();
    const char* p = argv[i] + 7;
    for (int step = 0;; step++) {
      int w, h;
      const uint32_t* cv = menu_render(&w, &h);
      char p2[1200];
      snprintf(p2, sizeof(p2), "%s_menu%02d.bmp", out, step);
      if (cv) {
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom((void*)cv, w, h, 32, w * 4, SDL_PIXELFORMAT_ABGR8888);
        if (s) { SDL_SaveBMP(s, p2); SDL_FreeSurface(s); }
      }
      int act = menu_take_action();
      if (log) fprintf(log, "menu step %d: open=%d action=%d restartPending=%d\n", step, menu_is_open(), act, menu_restart_pending());
      if (!*p) break;
      char name[32] = {0};
      int k = 0;
      while (*p && *p != ',' && k < 31) name[k++] = *p++;
      if (*p == ',') p++;
      SDL_Event ev;
      memset(&ev, 0, sizeof(ev));
      if (!strncmp(name, "Pad:", 4)) {
        ev.type = SDL_CONTROLLERBUTTONDOWN;
        ev.cbutton.button = (Uint8)SDL_GameControllerGetButtonFromString(name + 4);
      } else {
        ev.type = SDL_KEYDOWN;
        ev.key.keysym.scancode = SDL_GetScancodeFromName(name);
      }
      if (!menu_is_open() && ev.type == SDL_KEYDOWN && menu_is_menu_key(ev.key.keysym.scancode)) menu_open();
      else menu_handle_event(&ev);
    }
  }
  if (log) {
    fprintf(log, "%d frames in %.2fs (%.0f fps), lag frames %ld\n", frames, secs, frames / secs, lagFrames);
    fclose(log);
  }
  if (wav) {
    uint32_t data = (uint32_t)wavSamples * 4, riff = data + 36, sr = 48000, br = 48000 * 4, fmt = 16;
    uint16_t pcm = 1, ch = 2, ba = 4, bits = 16;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); fwrite(&riff, 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav); fwrite(&fmt, 4, 1, wav);
    fwrite(&pcm, 2, 1, wav); fwrite(&ch, 2, 1, wav); fwrite(&sr, 4, 1, wav); fwrite(&br, 4, 1, wav);
    fwrite(&ba, 2, 1, wav); fwrite(&bits, 2, 1, wav); fwrite("data", 1, 4, wav); fwrite(&data, 4, 1, wav);
    fclose(wav);
  }
  rt_flush_entries();
  return 0;
}

// ------------------------------------------------------------------ main
int main(int argc, char** argv) {
  SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
  char* bp = SDL_GetBasePath();
  snprintf(s_base, sizeof(s_base), "%s", bp ? bp : ".\\");
  SDL_free(bp);
  char iniPath[1100], entriesPath[1100];
  path_join(iniPath, sizeof(iniPath), "contraforce.ini");
  path_join(entriesPath, sizeof(entriesPath), "entries_found.txt");
  settings_load(iniPath);
  bool test = false;
  for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--test")) test = true;
  s_noDialogs = test;
  if (test) for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--defaults")) {
    char rp[sizeof(g_set.romPath)];
    memcpy(rp, g_set.romPath, sizeof(rp));
    settings_defaults(&g_set);
    memcpy(g_set.romPath, rp, sizeof(rp));
  }

  SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
  SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
  SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_NAME, SDL_GetError(), NULL);
    return 1;
  }
  int romSize = 0;
  uint8_t* rom = load_rom(argc, argv, &romSize);
  if (!rom) return 1;
  if (!rt_init(rom, romSize)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_NAME, "Failed to load the ROM (expected an MMC3 cartridge).", NULL);
    return 1;
  }
  rt_set_entries_path(entriesPath);
  menu_set_rom_font(rom, romSize);
  if (test) return run_test(argc, argv);

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  int ww, wh;
  window_size_for_scale(g_set.windowScale, &ww, &wh);
  s_win = SDL_CreateWindow(APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                           SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!s_win) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_NAME, SDL_GetError(), NULL); return 1; }
  SDL_GLContext ctx = SDL_GL_CreateContext(s_win);
  if (!ctx || !video_init(s_win)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_NAME, "OpenGL 3.3 is required.", s_win);
    return 1;
  }
  apply_fullscreen();
  SDL_GL_SetSwapInterval(g_set.vsync ? 1 : 0);
  pad_init();
  open_audio();
  // diagnostics: contraforce_log.txt next to the exe (GL driver, display, window)
  char logPath[1100];
  path_join(logPath, sizeof(logPath), "contraforce_log.txt");
  FILE* dlog = fopen(logPath, "w");
  if (dlog) {
    SDL_DisplayMode dm;
    SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(s_win) < 0 ? 0 : SDL_GetWindowDisplayIndex(s_win), &dm);
    int dw0, dh0;
    SDL_GL_GetDrawableSize(s_win, &dw0, &dh0);
    fprintf(dlog, "GL %s | %s | %s\n", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER),
            (const char*)glGetString(GL_VENDOR));
    fprintf(dlog, "display %dx%d %d Hz, drawable %dx%d, window flags %08X, fullscreen=%d mode=%d renderRes=%d\n",
            dm.w, dm.h, dm.refresh_rate, dw0, dh0, SDL_GetWindowFlags(s_win), g_set.fullscreen, g_set.fsMode, g_set.renderRes);
    fflush(dlog);
  }
  int snapAt = 0;  // --snap=N: save what the window shows after N refreshes, then quit
  for (int i = 1; i < argc; i++) if (!strncmp(argv[i], "--snap=", 7)) snapAt = atoi(argv[i] + 7);
  int refreshes = 0;

  int appliedFs = g_set.fullscreen, appliedFsMode = g_set.fsMode, appliedFsRes = g_set.fsResolution;
  int appliedRate = g_set.refreshRate, appliedVsync = g_set.vsync, appliedScale = g_set.windowScale;
  int appliedWs = g_set.widescreen, appliedAspect = g_set.aspect;
  const double frameDur = 1.0 / kFrameRate;
  const double freq = (double)SDL_GetPerformanceFrequency();
  Uint64 last = SDL_GetPerformanceCounter();
  double acc = 0;
  int refreshCount = 0;
  bool running = true, comboHeld = false;
  unsigned padHkPrev = 0;
  Uint32 lastEntriesFlush = SDL_GetTicks(), fpsTimer = SDL_GetTicks();
  int fpsFrames = 0, fps = 0;
  viewer_init(s_win, s_base);
  g_menuSound = menu_sound;
  menu_notice(7000, "Press F2 or L3 + R3 for settings");

  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      pad_handle_event(&e);
      if (e.type == SDL_QUIT) running = false;
      if (viewer_active()) {   // the 3D viewer takes the keyboard, mouse and controller
        if (e.type == SDL_KEYDOWN && !e.key.repeat &&
            ((e.key.keysym.scancode == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) || e.key.keysym.scancode == SDL_SCANCODE_F11))
          g_set.fullscreen ^= 1;
        else viewer_event(&e);
        continue;
      }
      if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        SDL_Scancode sc = e.key.keysym.scancode;
        if ((sc == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) || (sc == SDL_SCANCODE_F11 && !menu_is_open())) {
          g_set.fullscreen ^= 1;
          continue;
        }
        if (!menu_is_open()) {
          if (menu_is_menu_key(sc)) { menu_open(); continue; }
          if (sc == g_set.hotkey[HK_SAVE]) save_state();
          if (sc == g_set.hotkey[HK_LOAD]) load_state();
          if (sc == g_set.hotkey[HK_SCREENSHOT]) screenshot(s_lastExt);
          continue;
        }
      }
      if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE && !menu_is_open()) {
        menu_open();
        continue;
      }
      if (menu_is_open()) menu_handle_event(&e);
    }
    bool combo = pad_menu_combo();
    if (combo && !comboHeld) { if (viewer_active()) viewer_close(); else if (menu_is_open()) menu_close(); else menu_open(); }
    comboHeld = combo;
    if (viewer_take_closed()) menu_open_extras();   // back from a viewer: to the Extras page

    // gamepad shoulder / trigger hotkeys
    unsigned padHk = menu_is_open() || viewer_active() ? 0 : pad_hotkeys();
    if ((padHk & PADHK_SAVE) && !(padHkPrev & PADHK_SAVE)) save_state();
    if ((padHk & PADHK_LOAD) && !(padHkPrev & PADHK_LOAD)) load_state();
    padHkPrev = padHk;

    int act = menu_take_action();
    switch (act) {
      case MA_SAVE: save_state(); break;
      case MA_LOAD: load_state(); break;
      case MA_RESET:
        rt_reset();
        rewind_clear();
        if (menu_restart_pending()) { open_audio(); menu_restart_done(); }
        if (s_audio) SDL_ClearQueuedAudio(s_audio);
        settings_save(iniPath);
        menu_toast("Game restarted");
        break;
      case MA_QUIT: running = false; break;
      case MA_CLOSED: settings_save(iniPath); break;
      case MA_VIEW_BOX: case MA_VIEW_CART: case MA_VIEW_MANUAL: {
        int kind = act == MA_VIEW_BOX ? VIEW_BOX : act == MA_VIEW_CART ? VIEW_CART : VIEW_MANUAL;
        if (viewer_available(kind)) viewer_open(kind);
        else { menu_open_extras(); menu_toast("Pictures not found: run tools\\prepare_extras.py"); }
        break;
      }
      default: break;
    }

    // apply display settings changed in the menu
    // display-mode switches take a second or two each (the screen blanks), so changes made in
    // the menu are applied once it closes; resolution / refresh only matter in exclusive mode
    bool fsModeChanged = appliedFsMode != g_set.fsMode ||
                         (g_set.fsMode == FS_EXCLUSIVE && (appliedFsRes != g_set.fsResolution || appliedRate != g_set.refreshRate));
    if (!menu_is_open() && (appliedFs != g_set.fullscreen || (g_set.fullscreen && fsModeChanged))) {
      apply_fullscreen();
      appliedFs = g_set.fullscreen; appliedFsMode = g_set.fsMode; appliedFsRes = g_set.fsResolution; appliedRate = g_set.refreshRate;
    }
    if (appliedVsync != g_set.vsync) { SDL_GL_SetSwapInterval(g_set.vsync ? 1 : 0); appliedVsync = g_set.vsync; }
    if (!g_set.fullscreen && (appliedScale != g_set.windowScale || appliedWs != g_set.widescreen || appliedAspect != g_set.aspect)) {
      window_size_for_scale(g_set.windowScale, &ww, &wh);
      SDL_SetWindowSize(s_win, ww, wh);
      SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    appliedScale = g_set.windowScale; appliedWs = g_set.widescreen; appliedAspect = g_set.aspect;

    // ---- pacing: lock to N refreshes per game frame on 60/120/180/240 Hz, otherwise run by the clock
    int refresh = display_refresh();
    int lockN = 0;
    if (g_set.syncMode == SYNC_AUTO && g_set.vsync) {
      int n = (int)floor(refresh / kFrameRate + 0.5);
      if (n >= 1 && fabs(refresh - n * kFrameRate) / refresh < 0.02) lockN = n;
    }
    Uint64 now = SDL_GetPerformanceCounter();
    double dt = (now - last) / freq;
    last = now;
    const Uint8* ks = SDL_GetKeyboardState(NULL);
    bool paused = menu_is_open() || viewer_active();
    bool rewinding = !paused && ((g_set.hotkey[HK_REWIND] >= 0 && ks[g_set.hotkey[HK_REWIND]]) || (padHk & PADHK_REWIND));
    bool fast = !paused && !rewinding &&
                ((g_set.hotkey[HK_FAST] >= 0 && ks[g_set.hotkey[HK_FAST]]) || (padHk & PADHK_FAST));
    if (rewinding && !s_rewinding && s_audio) SDL_ClearQueuedAudio(s_audio);
    s_rewinding = rewinding;
    int framesRun = 0;
    if (!paused) {
      if (lockN) {
        if (++refreshCount >= lockN) { refreshCount = 0; game_tick(); framesRun++; }
      } else {
        acc += dt;
        if (acc > 0.25) acc = frameDur;
        while (acc >= frameDur) { game_tick(); acc -= frameDur; framesRun++; }
        refreshCount = framesRun ? 0 : refreshCount + 1;
      }
      if (fast) for (int i = 0; i < 4; i++) { rewind_push(); run_game_frame(false); framesRun++; }
    }
    fpsFrames += framesRun;

    // 120 Hz+: the refreshes between game frames show the frame again, black (BFI), or a blend
    bool between = !paused && !fast && ((lockN >= 2 && refreshCount != 0) || (!lockN && refresh >= 100 && !framesRun));
    bool showImage = !(between && g_set.hzMode == HZ_BFI);
    video_set_blend_override(between && g_set.hzMode == HZ_BLEND ? 1.0f : -1.0f);

    if (paused) menu_sfx_feed_paused();

    if (SDL_GetTicks() - fpsTimer >= 1000) {
      fps = fpsFrames;
      fpsFrames = 0;
      fpsTimer = SDL_GetTicks();
    }
    if (g_set.showFps) {
      char st[160];
      snprintf(st, sizeof(st), "%d FPS  %d HZ%s  BLOCKS %u  INTERP %u  NEW %d", fps, refresh, lockN ? " LOCKED" : "",
               g_rtStats.frameBlocks, g_rtStats.frameInterp, g_rtStats.newEntries);
      menu_set_status(st);
    } else {
      menu_set_status(NULL);
    }

    int dw, dh;
    SDL_GL_GetDrawableSize(s_win, &dw, &dh);
    if (viewer_active()) {
      viewer_update(dt, pad_first());
      viewer_render(dw, dh);
    } else {
      int ow = 0, oh = 0;
      const uint32_t* ov = menu_render(&ow, &oh);
      video_draw(dw, dh, !showImage, ov, ow, oh);
    }
    refreshes++;
    if (dlog && (refreshes == 1 || refreshes == 120)) {
      GLenum err = glGetError();
      fprintf(dlog, "refresh %d: drawable %dx%d, GL error %04X, frames run %u\n", refreshes, dw, dh, err, s_inputFrame);
      fflush(dlog);
    }
    if (snapAt && refreshes == snapAt) {
      uint32_t* px = malloc((size_t)dw * dh * 4);
      glPixelStorei(GL_PACK_ALIGNMENT, 4);
      glReadBuffer(GL_BACK);
      for (int y = 0; y < dh; y++) glReadPixels(0, dh - 1 - y, dw, 1, GL_BGRA, GL_UNSIGNED_BYTE, px + (size_t)y * dw);
      char sp[1200];
      path_join(sp, sizeof(sp), "snap.bmp");
      SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(px, dw, dh, 32, dw * 4, SDL_PIXELFORMAT_XRGB8888);
      if (s) { SDL_SaveBMP(s, sp); SDL_FreeSurface(s); }
      free(px);
      running = false;
    }
    SDL_GL_SwapWindow(s_win);
    if (!g_set.vsync || paused) SDL_Delay(paused ? 8 : 1);

    if (SDL_GetTicks() - lastEntriesFlush > 5000) { rt_flush_entries(); lastEntriesFlush = SDL_GetTicks(); }
  }
  rt_flush_entries();
  settings_save(iniPath);
  if (s_audio) SDL_CloseAudioDevice(s_audio);
  SDL_GL_DeleteContext(ctx);
  SDL_DestroyWindow(s_win);
  SDL_Quit();
  return 0;
}
