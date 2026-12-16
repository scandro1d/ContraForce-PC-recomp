// In-game settings menu (F2 / Esc, or L3+R3 on a gamepad), drawn into a small RGBA canvas with
// a built-in 5x7 font. The game is paused while it is open. Pop-up messages and the 3D viewer's
// text use the game's own font, read from the ROM at start-up (menu_set_rom_font).
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include "menu.h"
#include "config.h"

#define CW 480
#define CH 270
static uint32_t s_canvas[CW * CH];
// the 3D viewer's text: a taller canvas as wide as the window's shape
#define HUD_CH 360
#define HUD_MAXW (HUD_CH * 3)
static uint32_t s_hudCanvas[HUD_MAXW * HUD_CH];
static uint32_t* s_cv = s_canvas;   // canvas being drawn into
static int s_cw = CW, s_ch = CH;

// 5x7 glyphs for ' '..'_' (lowercase is drawn as uppercase); bit 4 = leftmost column
static const uint8_t kFont[64][7] = {
  {0,0,0,0,0,0,0},{4,4,4,4,4,0,4},{10,10,0,0,0,0,0},{10,31,10,10,31,10,0},{4,15,20,14,5,30,4},
  {24,25,2,4,8,19,3},{12,18,20,8,21,18,13},{4,4,0,0,0,0,0},{2,4,8,8,8,4,2},{8,4,2,2,2,4,8},
  {0,4,21,14,21,4,0},{0,4,4,31,4,4,0},{0,0,0,0,12,4,8},{0,0,0,31,0,0,0},{0,0,0,0,0,12,12},
  {0,1,2,4,8,16,0},{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{31,2,4,2,1,17,14},
  {2,6,10,18,31,2,2},{31,16,30,1,1,17,14},{6,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
  {14,17,17,15,1,2,12},{0,12,12,0,12,12,0},{0,12,12,0,12,4,8},{2,4,8,16,8,4,2},{0,0,31,0,31,0,0},
  {8,4,2,1,2,4,8},{14,17,1,2,4,0,4},{14,17,1,13,21,21,14},{14,17,17,17,31,17,17},{30,17,17,30,17,17,30},
  {14,17,16,16,16,17,14},{28,18,17,17,17,18,28},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
  {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},
  {16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,17,25,21,19,17,17},{14,17,17,17,17,17,14},
  {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},
  {31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},
  {17,17,10,4,10,17,17},{17,17,17,10,4,4,4},{31,1,2,4,8,16,31},{14,8,8,8,8,8,14},{0,16,8,4,2,1,0},
  {14,2,2,2,2,2,14},{4,10,17,0,0,0,0},{0,0,0,0,0,0,31}};

static inline uint32_t rgba(int r, int g, int b, int a) { return (uint32_t)(r | (g << 8) | (b << 16) | (a << 24)); }

static void fill(int x, int y, int w, int h, uint32_t c) {
  for (int j = y; j < y + h; j++) {
    if (j < 0 || j >= s_ch) continue;
    for (int i = x; i < x + w; i++) if (i >= 0 && i < s_cw) s_cv[j * s_cw + i] = c;
  }
}

static int text(int x, int y, uint32_t c, const char* s) {
  for (; *s; s++) {
    int ch = toupper((unsigned char)*s);
    if (ch < 32 || ch > 95) ch = '?';
    const uint8_t* g = kFont[ch - 32];
    for (int r = 0; r < 7; r++)
      for (int b = 0; b < 5; b++)
        if (g[r] & (16 >> b)) {
          int px = x + b, py = y + r;
          if (px >= 0 && px < s_cw && py >= 0 && py < s_ch) {
            s_cv[py * s_cw + px] = c;
            if (py + 1 < s_ch && px + 1 < s_cw) {
              uint32_t* sh = &s_cv[(py + 1) * s_cw + px + 1];
              if ((*sh >> 24) < 200) *sh = rgba(0, 0, 0, 220);
            }
          }
        }
    x += 6;
  }
  return x;
}
static int text_w(const char* s) { return (int)strlen(s) * 6; }

// ------------------------------------------------------------------ the game's font
// Contra Force writes all its text ("NEOCITY 1992", the stage and score screens) with one 8x8
// font: one colour, 2 px wide strokes, 7 rows tall under a blank top row. It is in the
// background tiles of CHR bank $7C (1 KB): '1'-'9' $01-$09, '0' $0A, '-' $0B, '?' $0C, '!' $0D,
// A-Z $11-$2A, '.' $2C, ',' $2D, '\'' $2E. It is read from the ROM at start-up; nothing from the
// game is stored here. Characters the game has no glyph for are drawn in the same style: a few
// by hand below, the rest from the 5x7 menu font with its strokes doubled.
static uint8_t s_rf[96][8];   // ASCII ' '..DEL, bit 7 = leftmost column
static const struct { char c; uint8_t rows[8]; } kRfExtra[] = {
  {'+', {0x00, 0x18, 0x18, 0x7e, 0x7e, 0x18, 0x18, 0x00}},
  {'/', {0x00, 0x03, 0x06, 0x0c, 0x18, 0x30, 0x60, 0x00}},
  {':', {0x00, 0x18, 0x18, 0x00, 0x00, 0x18, 0x18, 0x00}},
  {'(', {0x00, 0x0c, 0x18, 0x30, 0x30, 0x30, 0x18, 0x0c}},
  {')', {0x00, 0x30, 0x18, 0x0c, 0x0c, 0x0c, 0x18, 0x30}},
  {'=', {0x00, 0x00, 0x7e, 0x7e, 0x00, 0x7e, 0x7e, 0x00}},
  {'%', {0x00, 0x62, 0x66, 0x0c, 0x18, 0x30, 0x66, 0x46}}};

void menu_set_rom_font(const uint8_t* rom, int size) {
  // fallback for every character: the 5x7 pattern with each stroke 2 px wide, in rows 1-7
  for (int c = 0; c < 64; c++)
    for (int r = 0; r < 7; r++) {
      uint8_t p = kFont[c][r], o = 0;
      for (int b = 0; b < 5; b++)
        if (p & (16 >> b)) o |= (uint8_t)(0xc0 >> (b + 1));
      s_rf[c][r + 1] = o;
    }
  for (int i = 0; i < (int)(sizeof(kRfExtra) / sizeof(kRfExtra[0])); i++) memcpy(s_rf[kRfExtra[i].c - 32], kRfExtra[i].rows, 8);
  if (rom && size >= 16 && !memcmp(rom, "NES\x1a", 4)) {
    long ofs = 16 + (rom[6] & 4 ? 512 : 0) + (long)rom[4] * 16384 + 0x7c * 1024;
    if (rom[5] * 8192 >= 0x7c * 1024 + 0x300 && ofs + 0x300 <= size) {
      const uint8_t* t = rom + ofs;
      static const struct { char c; int t; } kMap[] = {{'0', 0x0a}, {'-', 0x0b}, {'?', 0x0c}, {'!', 0x0d},
                                                       {'.', 0x2c}, {',', 0x2d}, {'\'', 0x2e}};
      for (int i = 0; i < 9; i++)
        for (int r = 0; r < 8; r++) s_rf['1' + i - 32][r] = t[(1 + i) * 16 + r] | t[(1 + i) * 16 + 8 + r];
      for (int i = 0; i < 26; i++)
        for (int r = 0; r < 8; r++) s_rf['A' + i - 32][r] = t[(0x11 + i) * 16 + r] | t[(0x11 + i) * 16 + 8 + r];
      for (int i = 0; i < (int)(sizeof(kMap) / sizeof(kMap[0])); i++)
        for (int r = 0; r < 8; r++) s_rf[kMap[i].c - 32][r] = t[kMap[i].t * 16 + r] | t[kMap[i].t * 16 + 8 + r];
    }
  }
  memset(s_rf[0], 0, 8);
}

static const uint8_t* rf_glyph(int ch) {
  ch = toupper(ch);   // the game has capitals only
  if (ch < 32 || ch > 127) ch = '?';
  return s_rf[ch - 32];
}
static bool rf_px(const uint8_t* g, int x, int y) { return x >= 0 && x < 8 && y >= 0 && y < 8 && (g[y] & (0x80 >> x)); }

// game-font text at `scale` x, 8 * scale px per character like the game, with a 1 px (x scale)
// black outline so it reads on any background
static int gtext(int x, int y, uint32_t c, const char* s, int scale) {
  const uint32_t edge = rgba(0, 0, 0, 255);
  for (; *s; s++, x += 8 * scale) {
    const uint8_t* g = rf_glyph((unsigned char)*s);
    for (int gy = -1; gy <= 8; gy++)
      for (int gx = -1; gx <= 8; gx++) {
        bool on = rf_px(g, gx, gy), near = false;
        if (!on)
          for (int dy = -1; dy <= 1 && !near; dy++)
            for (int dx = -1; dx <= 1; dx++) if (rf_px(g, gx + dx, gy + dy)) { near = true; break; }
        if (!on && !near) continue;
        for (int sy = 0; sy < scale; sy++)
          for (int sx = 0; sx < scale; sx++) {
            int px = x + gx * scale + sx, py = y + gy * scale + sy;
            if (px < 0 || px >= s_cw || py < 0 || py >= s_ch) continue;
            uint32_t* d = &s_cv[py * s_cw + px];
            if (on) *d = c;
            else if (*d != c) *d = edge;   // never over the letter before
          }
      }
  }
  return x;
}
static int gtext_w(const char* s, int scale) { return (int)strlen(s) * 8 * scale; }

// ------------------------------------------------------------------ menu model
enum { IT_PAGE, IT_CHOICE, IT_INT, IT_BOOL, IT_ACTION, IT_CONFIRM, IT_KEY, IT_PAD, IT_HOTKEY, IT_INFO, IT_BACK };
enum { P_MAIN, P_DISPLAY, P_EFFECTS, P_COLOR, P_ENH, P_CHEATS, P_AUDIO, P_KEYS1, P_KEYS2, P_PAD1, P_PAD2, P_HOTKEYS,
       P_EXTRAS, P_CONFIRM, P_COUNT };

typedef struct Item {
  const char* label;
  int type;
  int* val;
  int lo, hi, step;
  const char* const* names;
  int arg;      // page / action / player * 16 + button
  const char* help;
  int restart;  // only takes effect after restarting the game
} Item;

static const char* const kOnOff[] = {"Off", "On"};
static const char* const kWs[] = {"Off (4:3)", "16:9 extended view", "16:9 stretch", "16:9 zoom (crop)"};
static const char* const kFilter[] = {"Nearest", "Sharp bilinear", "Bilinear", "Scale2x smooth"};
static const char* const kShader[] = {"Clean", "CRT aperture grille", "CRT slot mask", "CRT shadow mask",
                                      "Scanlines", "LCD grid", "Composite video"};
static const char* const kAspect[] = {"4:3 (original TV)", "Square pixels", "Stretch"};
static const char* const kSync[] = {"Auto (lock to 60/120/180/240 Hz)", "Timed (any refresh rate)"};
static const char* const kHz[] = {"Repeat frames", "Black frame insertion", "Frame blending"};
static const char* const kRes[] = {"Window size", "1080p", "1440p", "4K (2160p)"};
static const char* const kFsRes[] = {"Desktop", "1920x1080", "2560x1440", "3840x2160 (4K)"};
static const char* const kFsMode[] = {"Borderless", "Exclusive"};
static const char* const kRate[] = {"Desktop", "60 Hz", "120 Hz", "144 Hz", "240 Hz"};
static const char* const kBorder[] = {"Black", "Blurred game image"};
static const char* const kColor[] = {"Raw RGB", "CRT-like"};
static const char* const kScale[] = {"", "1x", "2x", "3x", "4x", "5x", "6x", "7x", "8x"};
static const char* const kOc[] = {"Off (original)", "2x CPU", "3x CPU", "4x CPU"};
static const char* const kLives[LIVES_CHOICES] = {"3 (original)", "5", "7", "10", "30", "60", "99"};
static const char* const kSr[] = {"44100 Hz", "48000 Hz", "96000 Hz"};
static const char* const kPadFR[] = {"Off", "Triggers: RT fast, LT rewind", "Shoulders: RB fast, LB rewind"};
static const char* const kPadSL[] = {"Off", "Triggers: RT save, LT load", "Shoulders: RB save, LB load"};
static const char* const kLat[] = {"Low (25 ms)", "Normal (45 ms)", "Safe (90 ms)"};

static const char* const kPageTitle[P_COUNT] = {
  "CONTRA FORCE RECOMP", "DISPLAY", "SCREEN EFFECTS", "COLOUR", "ENHANCEMENTS", "CHEATS", "AUDIO",
  "KEYBOARD - PLAYER 1", "KEYBOARD - PLAYER 2", "GAMEPAD - PLAYER 1", "GAMEPAD - PLAYER 2", "HOTKEYS",
  "EXTRAS", "ARE YOU SURE?"};

static Item s_items[P_COUNT][24];
static int s_count[P_COUNT];

static void add(int page, Item it) { s_items[page][s_count[page]++] = it; }
static void addr(int page, Item it) { it.restart = 1; add(page, it); }

static void build(void) {
  if (s_count[P_MAIN]) return;
  Settings* s = &g_set;
  add(P_MAIN, (Item){"Resume", IT_ACTION, 0, 0, 0, 0, 0, MA_CLOSED, NULL});
  add(P_MAIN, (Item){"Display", IT_PAGE, 0, 0, 0, 0, 0, P_DISPLAY, "Fullscreen, 4K, 60-240 Hz, aspect ratio"});
  add(P_MAIN, (Item){"Screen effects", IT_PAGE, 0, 0, 0, 0, 0, P_EFFECTS, "CRT shaders, filters, scanlines"});
  add(P_MAIN, (Item){"Colour", IT_PAGE, 0, 0, 0, 0, 0, P_COLOR, NULL});
  add(P_MAIN, (Item){"Enhancements", IT_PAGE, 0, 0, 0, 0, 0, P_ENH, "16:9, sprite flicker, slowdown, turbo"});
  add(P_MAIN, (Item){"Cheats", IT_PAGE, 0, 0, 0, 0, 0, P_CHEATS, "Starting lives"});
  add(P_MAIN, (Item){"Audio", IT_PAGE, 0, 0, 0, 0, 0, P_AUDIO, NULL});
  add(P_MAIN, (Item){"Keyboard - player 1", IT_PAGE, 0, 0, 0, 0, 0, P_KEYS1, NULL});
  add(P_MAIN, (Item){"Keyboard - player 2", IT_PAGE, 0, 0, 0, 0, 0, P_KEYS2, NULL});
  add(P_MAIN, (Item){"Gamepad - player 1", IT_PAGE, 0, 0, 0, 0, 0, P_PAD1, "First connected gamepad"});
  add(P_MAIN, (Item){"Gamepad - player 2", IT_PAGE, 0, 0, 0, 0, 0, P_PAD2, "Second connected gamepad"});
  add(P_MAIN, (Item){"Hotkeys", IT_PAGE, 0, 0, 0, 0, 0, P_HOTKEYS, NULL});
  add(P_MAIN, (Item){"Extras", IT_PAGE, 0, 0, 0, 0, 0, P_EXTRAS, "The box, the cartridge and the manual in 3D"});
  add(P_MAIN, (Item){"Save state", IT_ACTION, 0, 0, 0, 0, 0, MA_SAVE, "Keyboard key: Hotkeys page"});
  add(P_MAIN, (Item){"Load state", IT_ACTION, 0, 0, 0, 0, 0, MA_LOAD, "Keyboard key: Hotkeys page"});
  add(P_MAIN, (Item){"Restart game", IT_CONFIRM, 0, 0, 0, 0, 0, MA_RESET, "Power-cycle the console (unsaved progress is lost)"});
  add(P_MAIN, (Item){"Quit game", IT_CONFIRM, 0, 0, 0, 0, 0, MA_QUIT, "Save settings and exit to the desktop"});

  add(P_CONFIRM, (Item){"", IT_ACTION, 0, 0, 0, 0, 0, MA_NONE, NULL});
  add(P_CONFIRM, (Item){"Cancel", IT_BACK, 0, 0, 0, 0, 0, 0, NULL});

  add(P_DISPLAY, (Item){"Fullscreen", IT_BOOL, &s->fullscreen, 0, 1, 1, kOnOff, 0, "Also F11 / Alt+Enter"});
  add(P_DISPLAY, (Item){"Fullscreen type", IT_CHOICE, &s->fsMode, 0, FS_MODES - 1, 1, kFsMode, 0,
                        "Exclusive: pick resolution + refresh. Applies when the menu closes"});
  add(P_DISPLAY, (Item){"  Exclusive resolution", IT_CHOICE, &s->fsResolution, 0, RES_MODES - 1, 1, kFsRes, 0,
                        "Output resolution in exclusive fullscreen"});
  add(P_DISPLAY, (Item){"  Exclusive refresh rate", IT_CHOICE, &s->refreshRate, 0, RATE_MODES - 1, 1, kRate, 0,
                        "60 Hz up to 240 Hz, if your display supports it"});
  add(P_DISPLAY, (Item){"Render resolution", IT_CHOICE, &s->renderRes, 0, RES_MODES - 1, 1, kRes, 0,
                        "Screen effects drawn at up to 4K, then scaled to the window"});
  add(P_DISPLAY, (Item){"Window size", IT_CHOICE, &s->windowScale, 1, 8, 1, kScale, 0, "Used in windowed mode"});
  add(P_DISPLAY, (Item){"VSync", IT_BOOL, &s->vsync, 0, 1, 1, kOnOff, 0, NULL});
  add(P_DISPLAY, (Item){"Frame pacing", IT_CHOICE, &s->syncMode, 0, SYNC_MODES - 1, 1, kSync, 0,
                        "Auto gives perfectly even motion on 60/120/180/240 Hz"});
  add(P_DISPLAY, (Item){"120 Hz+ display mode", IT_CHOICE, &s->hzMode, 0, HZ_MODES - 1, 1, kHz, 0,
                        "What the extra refreshes show: BFI = CRT-like motion"});
  add(P_DISPLAY, (Item){"Aspect ratio", IT_CHOICE, &s->aspect, 0, ASPECT_MODES - 1, 1, kAspect, 0, NULL});
  add(P_DISPLAY, (Item){"Integer scaling", IT_BOOL, &s->integerScale, 0, 1, 1, kOnOff, 0, NULL});
  add(P_DISPLAY, (Item){"Border", IT_CHOICE, &s->border, 0, 1, 1, kBorder, 0, "Fills the sides in 4:3 mode"});
  add(P_DISPLAY, (Item){"Show FPS / stats", IT_BOOL, &s->showFps, 0, 1, 1, kOnOff, 0, NULL});

  add(P_EFFECTS, (Item){"Screen type", IT_CHOICE, &s->shader, 0, SH_MODES - 1, 1, kShader, 0, NULL});
  add(P_EFFECTS, (Item){"Upscaling filter", IT_CHOICE, &s->filter, 0, FILTER_MODES - 1, 1, kFilter, 0, NULL});
  add(P_EFFECTS, (Item){"Scanlines / grid", IT_INT, &s->scanlines, 0, 100, 5, 0, 0, NULL});
  add(P_EFFECTS, (Item){"Phosphor mask", IT_INT, &s->mask, 0, 100, 5, 0, 0, "Best at 1440p / 4K"});
  add(P_EFFECTS, (Item){"Curvature", IT_INT, &s->curvature, 0, 100, 5, 0, 0, NULL});
  add(P_EFFECTS, (Item){"Bloom / glow", IT_INT, &s->bloom, 0, 100, 5, 0, 0, NULL});
  add(P_EFFECTS, (Item){"Vignette", IT_INT, &s->vignette, 0, 100, 5, 0, 0, NULL});
  add(P_EFFECTS, (Item){"Frame blending", IT_INT, &s->frameBlend, 0, 100, 5, 0, 0,
                        "Phosphor persistence; also hides any leftover flicker"});

  add(P_COLOR, (Item){"Colour profile", IT_CHOICE, &s->colorCorrect, 0, 1, 1, kColor, 0, NULL});
  add(P_COLOR, (Item){"Brightness", IT_INT, &s->brightness, 50, 150, 5, 0, 0, NULL});
  add(P_COLOR, (Item){"Contrast", IT_INT, &s->contrast, 50, 150, 5, 0, 0, NULL});
  add(P_COLOR, (Item){"Saturation", IT_INT, &s->saturation, 0, 200, 5, 0, 0, NULL});
  add(P_COLOR, (Item){"Gamma", IT_INT, &s->gamma, 50, 150, 5, 0, 0, NULL});

  add(P_ENH, (Item){"Widescreen 16:9", IT_CHOICE, &s->widescreen, 0, WS_MODES - 1, 1, kWs, 0,
                    "Extended: shows more level at the sides where it is loaded"});
  add(P_ENH, (Item){"Remove sprite flicker", IT_BOOL, &s->noSpriteLimit, 0, 1, 1, kOnOff, 0,
                    "No 8-sprites-per-line limit: no flicker or dropout"});
  add(P_ENH, (Item){"Remove slowdown", IT_CHOICE, &s->overclock, 0, 3, 1, kOc, 0,
                    "Extra CPU time each frame so busy scenes stay full speed"});
  add(P_ENH, (Item){"Turbo speed", IT_INT, &s->turboRate, 5, 30, 1, 0, 0, "Presses per second for Turbo A / B"});

  addr(P_CHEATS, (Item){"Starting lives", IT_CHOICE, &s->startLives, 0, LIVES_CHOICES - 1, 1, kLives, 0,
                       "For each character. Restart the game for it to take effect"});

  add(P_AUDIO, (Item){"Audio", IT_BOOL, &s->audio, 0, 1, 1, kOnOff, 0, NULL});
  add(P_AUDIO, (Item){"Volume", IT_INT, &s->volume, 0, 100, 5, 0, 0, NULL});
  addr(P_AUDIO, (Item){"Sample rate", IT_CHOICE, &s->sampleRate, 0, SR_MODES - 1, 1, kSr, 0, NULL});
  addr(P_AUDIO, (Item){"Audio latency", IT_CHOICE, &s->latency, 0, LAT_MODES - 1, 1, kLat, 0,
                       "Lower = less delay; raise it if the sound crackles"});

  for (int b = 0; b < NES_BUTTONS; b++) {
    add(P_KEYS1, (Item){g_nesButtonNames[b], IT_KEY, &s->key[0][b], 0, 0, 0, 0, b, "Enter: rebind, Right: second key, Del: clear"});
    add(P_KEYS2, (Item){g_nesButtonNames[b], IT_KEY, &s->key[1][b], 0, 0, 0, 0, 16 + b, "Enter: rebind, Right: second key, Del: clear"});
    add(P_PAD1, (Item){g_nesButtonNames[b], IT_PAD, &s->pad[0][b], 0, 0, 0, 0, b, "Enter / A: rebind, Del / X: clear"});
    add(P_PAD2, (Item){g_nesButtonNames[b], IT_PAD, &s->pad[1][b], 0, 0, 0, 0, 16 + b, "Enter / A: rebind, Del / X: clear"});
  }
  add(P_PAD1, (Item){"Stick deadzone", IT_INT, &s->stickDeadzone, 0, 100, 5, 0, 0, "Left stick works as the D-pad"});
  for (int p = P_PAD1; p <= P_PAD2; p++) {
    add(p, (Item){"Fast forward / rewind", IT_CHOICE, &s->padFastRewind, 0, PADB_MODES - 1, 1, kPadFR, 0,
                  "Hold to use. Any gamepad. Shared with save / load"});
    add(p, (Item){"Save / load state", IT_CHOICE, &s->padStates, 0, PADB_MODES - 1, 1, kPadSL, 0,
                  "Any gamepad. Swaps with fast / rewind if both match"});
  }
  static const char* const kF2[] = {"F2 (fixed)"}, *const kF11[] = {"F11 (fixed)"};
  add(P_HOTKEYS, (Item){"Menu", IT_INFO, 0, 0, 0, 0, kF2, 0, "Esc also opens the menu. Gamepad: L3 + R3"});
  add(P_HOTKEYS, (Item){"Fullscreen", IT_INFO, 0, 0, 0, 0, kF11, 0, "Alt+Enter also toggles fullscreen"});
  for (int h = 0; h < HK_COUNT; h++)
    add(P_HOTKEYS, (Item){g_hotkeyNames[h], IT_HOTKEY, &s->hotkey[h], 0, 0, 0, 0, h,
                          "F1, F3-F10, F12. Taken keys swap. F2 menu, F11 fullscreen"});
  add(P_EXTRAS, (Item){"View box", IT_ACTION, 0, 0, 0, 0, 0, MA_VIEW_BOX, "Turn it around, zoom in on the artwork"});
  add(P_EXTRAS, (Item){"View cartridge", IT_ACTION, 0, 0, 0, 0, 0, MA_VIEW_CART, "The Game Pak, in 3D"});
  add(P_EXTRAS, (Item){"View manual", IT_ACTION, 0, 0, 0, 0, 0, MA_VIEW_MANUAL, "Leaf through the instruction booklet"});
  for (int p = 1; p < P_CONFIRM; p++) add(p, (Item){"Back", IT_BACK, 0, 0, 0, 0, 0, 0, NULL});
}

// ------------------------------------------------------------------ state
static bool s_open;
static int s_page, s_sel[P_COUNT], s_scroll[P_COUNT];
static int s_stack[8], s_depth;
static int s_action;
static int s_capture;        // 0 none, else item type being captured
static int s_captureSecond;  // keyboard: capturing the secondary key
static char s_toast[128];
static uint32_t s_toastUntil;
static char s_status[160];
static bool s_restartPending;  // a RESTART setting changed since the game was (re)started

bool menu_is_open(void) { return s_open; }
bool menu_restart_pending(void) { return s_restartPending; }
void menu_restart_done(void) { s_restartPending = false; }
bool menu_is_menu_key(SDL_Scancode sc) {
  return sc == SDL_SCANCODE_F2 || sc == SDL_SCANCODE_ESCAPE;
}
void menu_open(void) { build(); s_toast[0] = 0; s_open = true; s_page = P_MAIN; s_depth = 0; s_capture = 0; }
void menu_open_extras(void) {
  menu_open();
  s_stack[s_depth++] = P_MAIN;
  s_page = P_EXTRAS;
}
void menu_close(void) {
  s_open = false; s_capture = 0; s_action = MA_CLOSED;
  if (s_restartPending) menu_toast("Some changes apply after Restart game");
}
int menu_take_action(void) { int a = s_action; s_action = MA_NONE; return a; }

void menu_toast(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s_toast, sizeof(s_toast), fmt, ap);
  va_end(ap);
  s_toastUntil = SDL_GetTicks() + 2500;
}
void menu_notice(Uint32 ms, const char* text) {
  snprintf(s_toast, sizeof(s_toast), "%s", text);
  s_toastUntil = SDL_GetTicks() + ms;
}
void menu_set_status(const char* t) { snprintf(s_status, sizeof(s_status), "%s", t ? t : ""); }

static int* key2_for(Item* it) { return &g_set.key2[it->arg >> 4][it->arg & 15]; }

static void change(Item* it, int dir) {
  if (!it->val) return;
  if (it->type == IT_HOTKEY) { settings_cycle_hotkey(it->arg, dir); return; }
  int step = it->step ? it->step : 1;
  int v = *it->val + dir * step;
  if (it->type == IT_INT) { if (v < it->lo) v = it->lo; if (v > it->hi) v = it->hi; }
  else { if (v < it->lo) v = it->hi; if (v > it->hi) v = it->lo; }
  if (*it->val != v && it->restart) s_restartPending = true;
  *it->val = v;
  if (it->val == &g_set.padFastRewind || it->val == &g_set.padStates) settings_fix_pad_binds(it->val);
}

void (*g_menuSound)(void);

static void activate(Item* it) {
  if (g_menuSound) g_menuSound();
  switch (it->type) {
    case IT_PAGE:
      if (s_depth < 8) s_stack[s_depth++] = s_page;
      s_page = it->arg;
      break;
    case IT_BACK:
      s_page = s_depth ? s_stack[--s_depth] : P_MAIN;
      break;
    case IT_CONFIRM:
      s_items[P_CONFIRM][0].arg = it->arg;
      s_items[P_CONFIRM][0].label = it->arg == MA_QUIT ? "Yes, quit the game" : "Yes, restart the game";
      s_items[P_CONFIRM][0].help = s_items[P_CONFIRM][1].help = it->help;
      s_sel[P_CONFIRM] = 1;
      if (s_depth < 8) s_stack[s_depth++] = s_page;
      s_page = P_CONFIRM;
      break;
    case IT_ACTION:
      s_action = it->arg;
      if (it->arg == MA_CLOSED) menu_close();
      else if (it->arg != MA_QUIT) s_open = false;
      break;
    case IT_BOOL: case IT_CHOICE: change(it, +1); break;
    case IT_KEY: case IT_PAD: s_capture = it->type; s_captureSecond = 0; break;
    case IT_HOTKEY: settings_cycle_hotkey(it->arg, +1); break;
    default: break;
  }
}

static void nav(int dy, int dx, bool ok, bool back, bool del) {
  int n = s_count[s_page];
  int* sel = &s_sel[s_page];
  Item* it = &s_items[s_page][*sel];
  if (dy) *sel = (*sel + dy + n) % n;
  if (dx) {
    if (it->type == IT_KEY && dx > 0) { s_capture = IT_KEY; s_captureSecond = 1; }
    else change(it, dx);
  }
  if (del && it->val && (it->type == IT_KEY || it->type == IT_PAD || it->type == IT_HOTKEY)) {
    *it->val = -1;
    if (it->type == IT_KEY) *key2_for(it) = -1;
  }
  if (ok) activate(it);
  if (back) {
    if (s_page == P_MAIN) menu_close();
    else s_page = s_depth ? s_stack[--s_depth] : P_MAIN;
  }
}

void menu_handle_event(const SDL_Event* e) {
  if (!s_open) return;
  Item* it = &s_items[s_page][s_sel[s_page]];
  if (s_capture) {
    if (e->type == SDL_KEYDOWN && !e->key.repeat) {
      SDL_Scancode sc = e->key.keysym.scancode;
      if (sc == SDL_SCANCODE_ESCAPE) { s_capture = 0; return; }
      if (s_capture == IT_KEY) {
        if (s_captureSecond) *key2_for(it) = sc; else *it->val = sc;
        s_capture = 0;
      }
    } else if (e->type == SDL_CONTROLLERBUTTONDOWN && s_capture == IT_PAD) {
      *it->val = e->cbutton.button;
      s_capture = 0;
    }
    return;
  }
  if (e->type == SDL_KEYDOWN) {
    SDL_Scancode sc = e->key.keysym.scancode;
    if (sc != SDL_SCANCODE_ESCAPE && menu_is_menu_key(sc)) { if (!e->key.repeat) menu_close(); return; }
    switch (sc) {
      case SDL_SCANCODE_UP: nav(-1, 0, false, false, false); break;
      case SDL_SCANCODE_DOWN: nav(1, 0, false, false, false); break;
      case SDL_SCANCODE_LEFT: nav(0, -1, false, false, false); break;
      case SDL_SCANCODE_RIGHT: nav(0, 1, false, false, false); break;
      case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: nav(0, 0, true, false, false); break;
      case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: nav(0, 0, false, true, false); break;
      case SDL_SCANCODE_DELETE: nav(0, 0, false, false, true); break;
      default: break;
    }
  } else if (e->type == SDL_CONTROLLERBUTTONDOWN) {
    switch (e->cbutton.button) {
      case SDL_CONTROLLER_BUTTON_DPAD_UP: nav(-1, 0, false, false, false); break;
      case SDL_CONTROLLER_BUTTON_DPAD_DOWN: nav(1, 0, false, false, false); break;
      case SDL_CONTROLLER_BUTTON_DPAD_LEFT: nav(0, -1, false, false, false); break;
      case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav(0, 1, false, false, false); break;
      case SDL_CONTROLLER_BUTTON_A: nav(0, 0, true, false, false); break;
      case SDL_CONTROLLER_BUTTON_B: nav(0, 0, false, true, false); break;
      case SDL_CONTROLLER_BUTTON_X: nav(0, 0, false, false, true); break;
      case SDL_CONTROLLER_BUTTON_START: menu_close(); break;
      default: break;
    }
  }
}

static void value_text(Item* it, char* buf, int n) {
  buf[0] = 0;
  switch (it->type) {
    case IT_BOOL: case IT_CHOICE: snprintf(buf, n, "%s", it->names[*it->val]); break;
    case IT_INT: snprintf(buf, n, "%d", *it->val); break;
    case IT_PAGE: case IT_CONFIRM: snprintf(buf, n, ">"); break;
    case IT_KEY: {
      const char* a = *it->val >= 0 ? SDL_GetScancodeName(*it->val) : "-";
      int k2 = *key2_for(it);
      const char* b = k2 >= 0 ? SDL_GetScancodeName(k2) : "-";
      snprintf(buf, n, "%s  /  %s", a, b);
      break;
    }
    case IT_HOTKEY: snprintf(buf, n, "%s", *it->val >= 0 ? SDL_GetScancodeName(*it->val) : "Off"); break;
    case IT_INFO: snprintf(buf, n, "%s", it->names[0]); break;
    case IT_PAD: {
      const char* p = *it->val >= 0 ? SDL_GameControllerGetStringForButton(*it->val) : NULL;
      snprintf(buf, n, "%s", p ? p : "-");
      break;
    }
    default: break;
  }
}

const uint32_t* menu_render(int* w, int* h) {
  bool toast = s_toast[0] && SDL_GetTicks() < s_toastUntil;
  if (!s_open && !toast && !s_status[0]) return NULL;
  memset(s_canvas, 0, sizeof(s_canvas));
  s_cv = s_canvas; s_cw = CW; s_ch = CH;
  if (s_open) {
    const uint32_t panel = rgba(10, 8, 12, 222), hi = rgba(150, 40, 40, 235);
    const uint32_t white = rgba(235, 232, 230, 255), dim = rgba(150, 145, 140, 255);
    const uint32_t accent = rgba(255, 190, 70, 255), warn = rgba(255, 110, 90, 255);
    int px = 50, py = 16, pw = CW - 100, ph = CH - 32;
    fill(px, py, pw, ph, panel);
    fill(px, py, pw, 1, accent);
    fill(px, py + ph - 1, pw, 1, accent);
    text(px + 10, py + 8, accent, kPageTitle[s_page]);
    int n = s_count[s_page], sel = s_sel[s_page];
    const int rows = 17, lh = 11;
    int* scroll = &s_scroll[s_page];
    if (sel < *scroll) *scroll = sel;
    if (sel >= *scroll + rows) *scroll = sel - rows + 1;
    bool anyRestart = false;
    for (int i = 0; i < n; i++) anyRestart |= s_items[s_page][i].restart != 0;
    for (int r = 0; r < rows && *scroll + r < n; r++) {
      int i = *scroll + r;
      Item* it = &s_items[s_page][i];
      int y = py + 24 + r * lh;
      if (i == sel) fill(px + 4, y - 2, pw - 8, lh, hi);
      int lx = text(px + 10, y, i == sel ? white : dim, it->label);
      if (it->restart) text(lx + 6, y, warn, "[RESTART]");
      char v[96];
      value_text(it, v, sizeof(v));
      if (i == sel && s_capture) snprintf(v, sizeof(v), "%s", s_capture == IT_PAD ? "press a button..." : "press a key...");
      if (it->type == IT_INT) {
        int bw = 60, bx = px + pw - 10 - bw - 30;
        fill(bx, y + 2, bw, 3, rgba(70, 60, 60, 255));
        fill(bx, y + 2, bw * (*it->val - it->lo) / (it->hi - it->lo ? it->hi - it->lo : 1), 3, accent);
      }
      text(px + pw - 10 - text_w(v), y, i == sel ? white : dim, v);
    }
    const char* help = s_items[s_page][sel].help;
    if (help) text(px + 10, py + ph - 12, dim, help);
    if (anyRestart)
      text(px + 10, py + ph - 24, warn, "[RESTART] = applies after Restart game or next launch");
    else if (s_page == P_MAIN && s_restartPending)
      text(px + 10, py + ph - 24, warn, "Some changed settings apply after Restart game");
  }
  if (toast) {   // in the game's font, on a panel like the menu's
    int tw = gtext_w(s_toast, 1) + 20, tx = (CW - tw) / 2, ty = CH - 34;
    fill(tx, ty, tw, 18, rgba(10, 8, 12, 225));
    fill(tx, ty, tw, 1, rgba(255, 190, 70, 255));
    fill(tx, ty + 17, tw, 1, rgba(255, 190, 70, 255));
    gtext(tx + 10, ty + 4, rgba(248, 248, 248, 255), s_toast, 1);
  }
  if (s_status[0] && !s_open) text(4, 4, rgba(200, 255, 200, 255), s_status);
  *w = CW;
  *h = CH;
  return s_canvas;
}

// ------------------------------------------------------------------ 3D viewer text
static void frame_box(int x, int y, int w, int h, uint32_t bg, uint32_t edge) {
  fill(x, y, w, h, bg);
  fill(x, y, w, 1, edge);
  fill(x, y + h - 1, w, 1, edge);
  fill(x, y, 1, h, edge);
  fill(x + w - 1, y, 1, h, edge);
}

const uint32_t* menu_render_viewer_hud(int winW, int winH, const ViewerHud* v, int* w, int* h, int btn[4]) {
  int cw = winH > 0 ? (int)((double)HUD_CH * winW / winH + 0.5) : HUD_CH * 16 / 9;
  if (cw < HUD_CH * 4 / 3) cw = HUD_CH * 4 / 3;   // narrower windows: the canvas is fitted with bars
  if (cw > HUD_MAXW) cw = HUD_MAXW;
  s_cv = s_hudCanvas; s_cw = cw; s_ch = HUD_CH;
  memset(s_hudCanvas, 0, (size_t)cw * HUD_CH * 4);
  const uint32_t accent = rgba(255, 190, 70, 255), red = rgba(200, 40, 30, 255);
  const uint32_t white = rgba(248, 248, 248, 255), dim = rgba(200, 196, 190, 255);
  const uint32_t panel = rgba(10, 8, 12, 222), hi = rgba(150, 40, 40, 235);
  // title (2x) and the line under it
  gtext((cw - gtext_w(v->title, 2)) / 2, 18, accent, v->title, 2);
  fill((cw - gtext_w(v->title, 2)) / 2, 38, gtext_w(v->title, 2), 2, red);
  if (v->sub && v->sub[0]) gtext((cw - gtext_w(v->sub, 1)) / 2, 46, white, v->sub, 1);
  if (v->loading) {
    const char* l = "LOADING...";
    gtext((cw - gtext_w(l, 1)) / 2, HUD_CH / 2 - 4, white, l, 1);
  }
  // the Controls button at the bottom
  const char* bl = "CONTROLS";
  int bw = gtext_w(bl, 1) + 24, bh = 18, bx = (cw - bw) / 2, by = HUD_CH - 30;
  frame_box(bx, by, bw, bh, v->hover ? hi : panel, accent);
  gtext(bx + 12, by + 5, v->hover ? white : dim, bl, 1);
  btn[0] = bx; btn[1] = by; btn[2] = bw; btn[3] = bh;
  if (v->hint && !v->loading) gtext((cw - gtext_w(v->hint, 1)) / 2, by - 18, white, v->hint, 1);
  // the table of controls, above the button
  if (v->ctlOpen && v->nrows > 0) {
    int colw[4] = {0}, gap = 16, lh = 13;
    for (int r = 0; r < v->nrows; r++)
      for (int c = 0; c < 4; c++)
        if (v->rows[r][c] && gtext_w(v->rows[r][c], 1) > colw[c]) colw[c] = gtext_w(v->rows[r][c], 1);
    int tbw = colw[0] + colw[1] + colw[2] + colw[3] + 3 * gap + 24;
    int tbh = v->nrows * lh + 12;
    int tx = (cw - tbw) / 2, ty = by - 10 - tbh;
    frame_box(tx, ty, tbw, tbh, panel, accent);
    for (int r = 0; r < v->nrows; r++) {
      int x = tx + 12, y = ty + 8 + r * lh;
      if (r == 1) fill(tx + 8, y - 3, tbw - 16, 1, rgba(255, 190, 70, 120));
      for (int c = 0; c < 4; c++) {
        const char* t = v->rows[r][c];
        if (t && t[0]) gtext(x, y, r == 0 || c == 0 ? accent : white, t, 1);
        x += colw[c] + gap;
      }
    }
  }
  s_cv = s_canvas; s_cw = CW; s_ch = CH;
  *w = cw;
  *h = HUD_CH;
  return s_hudCanvas;
}
