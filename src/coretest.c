// Headless core check: cf_coretest ROM FRAMES [press spec] -> writes coretest_<frame>.bmp
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "nes.h"
static void save_bmp(const char* path, int ext) {
  int w = 256 + 2 * ext, h = 240;
  FILE* f = fopen(path, "wb"); if (!f) return;
  int rs = w * 3, pad = (4 - rs % 4) % 4, sz = 54 + (rs + pad) * h;
  unsigned char hd[54] = {'B','M'}; *(int*)(hd+2)=sz; *(int*)(hd+10)=54; *(int*)(hd+14)=40; *(int*)(hd+18)=w; *(int*)(hd+22)=h;
  *(short*)(hd+26)=1; *(short*)(hd+28)=24; fwrite(hd,1,54,f);
  for (int y = h - 1; y >= 0; y--) { for (int x = 0; x < w; x++) { uint32_t c = g_fb[y*PPU_FB_W + PPU_MAX_EXT - ext + x]; unsigned char b[3]={c&255,(c>>8)&255,(c>>16)&255}; fwrite(b,1,3,f);} for(int k=0;k<pad;k++) fputc(0,f);} fclose(f);
}
int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); fseek(f,0,SEEK_END); long n = ftell(f); fseek(f,0,SEEK_SET);
  uint8_t* d = malloc(n); fread(d,1,n,f); fclose(f);
  if (!rt_init(d, (int)n)) { printf("init failed\n"); return 1; }
  int frames = atoi(argv[2]); const char* press = argc > 3 ? argv[3] : "";
  int ext = argc > 4 ? atoi(argv[4]) : 0; g_ppuEnh.ext = ext;
  if (argc > 5 && argv[5][0]=='i') g_rtForceInterp = true;
  rt_set_entries_path("coretest_entries.txt");
  for (int fr = 1; fr <= frames; fr++) {
    // press spec: BITS@FRAME+LEN,...  (bits: 1=A 2=B 4=Sel 8=Start 16=Up 32=Dn 64=L 128=R)
    uint8_t b = 0; const char* p = press;
    while (*p) { int bits=strtol(p,(char**)&p,10), at=0, len=1; if(*p=='@'){p++; at=strtol(p,(char**)&p,10);} if(*p=='+'){p++; len=strtol(p,(char**)&p,10);} if(fr>=at&&fr<at+len) b|=bits; if(*p==',')p++; else break; }
    g_padState[0] = b;
    rt_run_frame();
    if (fr % 100 == 0 || fr == frames) { char nm[64]; snprintf(nm, 64, "coretest_%04d.bmp", fr); save_bmp(nm, ext);
      printf("frame %d blocks=%u interp=%u pc=%04X new=%d\n", fr, g_rtStats.frameBlocks, g_rtStats.frameInterp, g_cpu.pc, g_rtStats.newEntries); }
  }
  rt_flush_entries();
  return 0;
}
