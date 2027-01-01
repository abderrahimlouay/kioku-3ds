#pragma once
#include <3ds.h>
#include <citro2d.h>
#include "../core/core.h"

// ---- text.c ----
enum { TEXT_LEFT, TEXT_CENTER, TEXT_RIGHT };
typedef struct { C3D_Tex tex; Tex3DS_SubTexture sub; int width, height; } Picture;
typedef struct { uint16_t glyph; uint8_t face, look, px; int16_t x, y, advance; bool rtl; int at; uint32_t color; } Glyph; // color: 0xRRGGBB or NO_COLOR; at: the byte in its run
typedef struct { int kind, x, y, width, height; uint32_t color; Picture *picture; } Mark;        // lines and pictures
typedef struct { Glyph *glyphs; int glyph_count, glyph_cap; Mark *marks; int mark_count, mark_cap; int width, height, answer; } Layout;
bool text_start(void);
void text_stop(void);
void text_frame(void); // before drawing each frame, when the GPU is idle
bool text_crowded(void); // some letters found no room: draw once more
Layout layout_make(const Page *page, int width, int px, int max_picture_height);
void layout_free(Layout *layout);
void layout_draw(const Layout *layout, int x, int y, int top, int bottom, uint32_t ink, bool dark);
// One line of interface text, cut with "..." when it is too long. Returns its width.
int label(const char *text, int x, int y, int px, uint32_t color, bool bold, int align, int max_width);

int label_height(int px, bool bold);
int label_width(const char *text, int px, bool bold);
void label_middle(const char *text, int x, int y, int px, uint32_t color, bool bold); // around this point

// ---- picture.c ----
Picture *picture_load(const char *name, int max_width, int max_height); // NULL when missing or not understood
void picture_free(Picture *picture);

// ---- audio.c ----
void audio_start(void);
void audio_stop(void);
bool audio_ready(void);
void audio_play(char **names, int count); // one after the other, instead of what is playing
void audio_silence(void);
