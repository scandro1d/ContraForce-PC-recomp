// builder.exe: builds ContraForce.exe from the user's own Contra Force (USA) ROM.
// Finds the ROM (this folder, or asks for it), checks it is the right dump, then runs build.bat,
// which recompiles the game and puts ContraForce.exe + SDL2.dll in this folder.
// usage: builder.exe [--rom=PATH] [--nopause]
#include <windows.h>
#include <bcrypt.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Contra Force (USA): SHA-1 of the whole .nes file, and of everything after the 16-byte iNES
// header (so dumps that differ only in the header are accepted too)
static const char* const kSha1File = "e8240b1304ed1924ba6c43375a7c92f9fd717085";
static const char* const kSha1Body = "146432b03e8351d3128394aaa62a24e01c548c7e";

static char s_dir[MAX_PATH];
static int s_pause = 1;

static void finish(int code) {
  if (s_pause) {
    printf("\nPress Enter to close.");
    fflush(stdout);
    getchar();
  }
  exit(code);
}

static int file_exists(const char* p) {
  DWORD a = GetFileAttributesA(p);
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static unsigned char* read_all(const char* p, long* n) {
  FILE* f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char* d = malloc(*n > 0 ? *n : 1);
  if (d && fread(d, 1, *n, f) != (size_t)*n) { free(d); d = NULL; }
  fclose(f);
  return d;
}

static void sha1_hex(const unsigned char* d, long n, char out[41]) {
  unsigned char h[20] = {0};
  BCRYPT_ALG_HANDLE alg;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, NULL, 0) == 0) {
    BCryptHash(alg, NULL, 0, (PUCHAR)d, (ULONG)n, h, 20);
    BCryptCloseAlgorithmProvider(alg, 0);
  }
  for (int i = 0; i < 20; i++) sprintf(out + i * 2, "%02x", h[i]);
}

// 1 = the right ROM, 0 = some other file
static int rom_ok(const char* path) {
  long n;
  unsigned char* d = read_all(path, &n);
  if (!d) return 0;
  char a[41], b[41] = "";
  sha1_hex(d, n, a);
  if (n > 16 && !memcmp(d, "NES\x1a", 4)) sha1_hex(d + 16, n - 16, b);
  free(d);
  return !strcmp(a, kSha1File) || !strcmp(b, kSha1Body);
}

static int pick_rom(char* out, int n) {
  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(ofn));
  out[0] = 0;
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFilter = "NES ROM (*.nes)\0*.nes\0All files\0*.*\0";
  ofn.lpstrFile = out;
  ofn.nMaxFile = n;
  ofn.lpstrInitialDir = s_dir;
  ofn.lpstrTitle = "Select your Contra Force (USA) NES ROM";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  return GetOpenFileNameA(&ofn) != 0;
}

// the ROM: --rom, the last one used, "Contra Force (USA).nes" here, any .nes here, or ask
static int find_rom(const char* given, char* out, int n) {
  if (given) { snprintf(out, n, "%s", given); return file_exists(out); }
  FILE* f = fopen("rom_path.txt", "r");
  if (f) {
    char line[MAX_PATH] = "";
    if (fgets(line, sizeof(line), f)) {
      line[strcspn(line, "\r\n")] = 0;
      for (int k = (int)strlen(line); k > 0 && line[k - 1] == ' '; k--) line[k - 1] = 0;
      if (line[0] && file_exists(line) && rom_ok(line)) { fclose(f); snprintf(out, n, "%s", line); return 1; }
    }
    fclose(f);
  }
  if (file_exists("Contra Force (USA).nes")) { snprintf(out, n, "%s\\Contra Force (USA).nes", s_dir); return 1; }
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA("*.nes", &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      char p[MAX_PATH];
      snprintf(p, sizeof(p), "%s\\%s", s_dir, fd.cFileName);
      if (rom_ok(p)) { FindClose(h); snprintf(out, n, "%s", p); return 1; }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
  }
  if (!s_pause) return 0;
  printf("No Contra Force ROM in this folder - choose it in the window that opened...\n");
  return pick_rom(out, n);
}

// remember the ROM for the game too, so it never has to ask (contraforce.ini, "rom = ...")
static void store_rom_in_ini(const char* rom) {
  long n = 0;
  unsigned char* old = read_all("contraforce.ini", &n);
  FILE* f = fopen("contraforce.ini", "wb");
  if (!f) { free(old); return; }
  if (!old) {
    fprintf(f, "[game]\r\nrom = %s\r\n", rom);
  } else {
    // replace the rom line, keep everything else
    int done = 0;
    char* text = malloc(n + 1);
    memcpy(text, old, n);
    text[n] = 0;
    for (char* line = text; *line;) {
      char* end = strchr(line, '\n');
      size_t len = end ? (size_t)(end - line + 1) : strlen(line);
      char* p = line;
      while (*p == ' ' || *p == '\t') p++;
      if (!done && !strncmp(p, "rom", 3) && (p[3] == ' ' || p[3] == '=' || p[3] == '\t')) {
        fprintf(f, "rom = %s\r\n", rom);
        done = 1;
      } else {
        fwrite(line, 1, len, f);
      }
      line += len;
    }
    if (!done) fprintf(f, "\r\n[game]\r\nrom = %s\r\n", rom);
    free(text);
    free(old);
  }
  fclose(f);
}

static int run_build(const char* rom) {
  char cmd[4 * MAX_PATH];
  snprintf(cmd, sizeof(cmd), "cmd.exe /d /c \"\"%s\\build.bat\" \"%s\"\"", s_dir, rom);
  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  memset(&si, 0, sizeof(si));
  si.cb = sizeof(si);
  if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, s_dir, &si, &pi)) return -1;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return (int)code;
}

int main(int argc, char** argv) {
  const char* given = NULL;
  for (int i = 1; i < argc; i++) {
    if (!strncmp(argv[i], "--rom=", 6)) given = argv[i] + 6;
    else if (!strcmp(argv[i], "--nopause")) s_pause = 0;
  }
  SetConsoleTitleA("Contra Force Recomp - Builder");
  GetModuleFileNameA(NULL, s_dir, sizeof(s_dir));
  char* slash = strrchr(s_dir, '\\');
  if (slash) *slash = 0;
  SetCurrentDirectoryA(s_dir);

  printf("Contra Force Recomp - Builder\n");
  printf("=============================\n\n");
  if (!file_exists("build.bat") || !file_exists("tools\\recomp.py")) {
    printf("This builder has to stay in the Contra Force Recomp folder (next to build.bat).\n");
    finish(1);
  }

  char rom[MAX_PATH];
  if (!find_rom(given, rom, sizeof(rom))) {
    printf("No ROM selected. Put your \"Contra Force (USA).nes\" in this folder and run the builder again.\n");
    finish(1);
  }
  printf("ROM: %s\n", rom);
  if (!rom_ok(rom)) {
    printf("\nThis is not the Contra Force (USA) ROM this port is made for (its SHA-1 does not match).\n");
    printf("Use a clean dump of Contra Force (USA).\n");
    finish(1);
  }
  printf("ROM check: OK (Contra Force (USA))\n\n");
  printf("Building - this takes a minute or two...\n\n");

  int code = run_build(rom);
  if (code != 0 || !file_exists("ContraForce.exe")) {
    printf("\nThe build failed (see the messages above).\n");
    printf("You need: Python 3 (python.org) and Visual Studio Build Tools with \"Desktop development with C++\".\n");
    finish(1);
  }
  store_rom_in_ini(rom);
  printf("\nDone! ContraForce.exe is ready in this folder:\n  %s\\ContraForce.exe\n", s_dir);
  printf("Settings, save states and screenshots are kept next to it. In game, F2 or L3+R3 opens the menu.\n");
  finish(0);
  return 0;
}
