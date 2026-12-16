#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <SDL.h>

enum { MA_NONE, MA_SAVE, MA_LOAD, MA_RESET, MA_QUIT, MA_CLOSED, MA_VIEW_BOX, MA_VIEW_CART, MA_VIEW_MANUAL };

bool menu_is_open(void);
void menu_open(void);
void menu_open_extras(void);   // the menu, at its Extras page (back from a 3D viewer)
void menu_close(void);
void menu_handle_event(const SDL_Event* e);
int menu_take_action(void);
void menu_toast(const char* fmt, ...);
void menu_notice(Uint32 ms, const char* text);   // a pop-up message shown for ms milliseconds
// reads the game's font from the ROM (pop-up messages and the 3D viewer's text use it)
void menu_set_rom_font(const uint8_t* rom, int size);
extern void (*g_menuSound)(void);   // set by main.c: the select sound, played when an item is chosen
void menu_set_status(const char* text);   // small status line (fps / coverage), NULL to hide
// returns the RGBA overlay canvas, or NULL when there is nothing to draw
const uint32_t* menu_render(int* w, int* h);
// true for the keys that open / close the menu: F2 and Esc
bool menu_is_menu_key(SDL_Scancode sc);
// a setting marked [RESTART] changed since the game was last (re)started
bool menu_restart_pending(void);
void menu_restart_done(void);

// the 3D viewer's text, drawn in the game's font into a canvas shaped like the window
typedef struct ViewerHud {
  const char* title;
  const char* sub;
  const char* hint;
  const char* rows[12][4];
  int nrows;
  bool loading, ctlOpen, hover;
} ViewerHud;
// btn: the Controls button's rect on the returned canvas (x, y, w, h)
const uint32_t* menu_render_viewer_hud(int winW, int winH, const ViewerHud* v, int* w, int* h, int btn[4]);
