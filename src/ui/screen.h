#pragma once
#include "ui.h"
#define TOP_W 400
#define LOW_W 320
#define SCREEN_H 240

typedef struct { uint32_t paper, panel, line, ink, faint, accent, again, hard, good, easy; } Theme;
extern Theme t;
extern C3D_RenderTarget *top_target, *low_target;
extern u32 down, held;
extern bool touching, tapped, dragged, leaving; // leaving: the HOME menu or the power button asked us to stop
extern int tx, ty, start_x, start_y, last_y;
extern int awake; // how many more pictures to draw

int64_t now(void);
u32 rgba(uint32_t c, int alpha);
void box(int x, int y, int w, int h, uint32_t c);
void panel(int x, int y, int w, int h, uint32_t c);
bool tick(void);  // one turn of a screen's loop; false when the program must end
bool begin(void); // false when nothing changed: the last picture stays and the battery rests
void lower(void);
void end(void);
void settle(void);
bool inside(int x, int y, int w, int h, int px, int py);
bool hit(int x, int y, int w, int h);
uint32_t shade(uint32_t c);
bool button(int x, int y, int w, int h, const char *text, const char *under, uint32_t color, uint32_t ink);
bool quiet_button(int x, int y, int w, int h, const char *text);
void set_theme(void);

// ---- keyboard.c ----
bool type_text(const char *hint, char *text, size_t size); // false when they cancel
