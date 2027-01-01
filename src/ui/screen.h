#pragma once
#include "ui.h"
#include "icons.h"
#define TOP_W 400
#define LOW_W 320
#define SCREEN_H 240

typedef struct {
    uint32_t paper, panel, line, ink, faint, accent; // accent: lines and letters; pick: what is chosen, under white letters
    uint32_t again, hard, good, easy, pick;          // white letters stand on these
    uint32_t again_ink, good_ink;                    // and these are letters
    uint32_t ground, back1, back2, on_ground, soft;  // the upper screen around the cards, and the cards further down the stack
} Theme;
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
void panel_over(int x, int y, int w, int h, uint32_t c, int alpha);
void lower(void);
void end(void);
void settle(void);
bool inside(int x, int y, int w, int h, int px, int py);
bool hit(int x, int y, int w, int h);
uint32_t shade(uint32_t c);
bool pressed(int x, int y, int w, int h);
bool icons_start(void);
void icons_stop(void);
void icon(int which, int x, int y, uint32_t c); // around this point
void rounded(int x, int y, int w, int h, uint32_t c);
void badge(char key, int x, int y, uint32_t c, uint32_t ink); // a button of the console, around this point
void words(const char *text, int x, int y, int px, uint32_t c, bool bold, int align, int max); // one line, its middle at y
int wrapped(const char *text, int x, int y, int w, int px, uint32_t c, int align); // returns the height
bool big_button(int x, int y, int w, int h, char key, const char *text, bool strong);
// Arabic turns the page around: these count from the side where reading starts, on a screen or card w wide.
bool turned(void);
int from_start(int x, int width, int w);
void start_words(const char *text, int x, int y, int px, uint32_t c, bool bold, int max, int w);
void end_words(const char *text, int x, int y, int px, uint32_t c, bool bold, int max, int w); // x from the other side
void ground(const char *title);               // the upper screen of most pages
void stack(int x, int y, int w, int h);       // a card on a stack of cards
void hints(const char *const *texts, const char *keys, int end); // what the buttons do, along the lower edge
bool header(const char *title);               // of the lower screen; true when they touch the arrow back
// A list that scrolls, in a part of the lower screen.
int list_drag(int scroll, int count, int h, int y, int room);
int list_show(int scroll, int at, int h, int room);
void list_bar(int scroll, int count, int h, int y, int room);
bool list_hit(int y, int h, int top, int room);
void set_theme(void);

// ---- keyboard.c ----
bool type_text(const char *hint, char *text, size_t size); // false when they cancel
