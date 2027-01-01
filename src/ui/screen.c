// The two screens, touch, and the few shapes every page is made of.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "screen.h"

static const Theme LIGHT = {0xE9EFF8, 0xFFFFFF, 0xCBD6E6, 0x13203A, 0x51607A, 0x1F4FA8, 0xB2352D, 0x8A5A00, 0x1F7A4D, 0x1F4FA8, 0x1F4FA8,
    0xB2352D, 0x1F7A4D, 0x1F4FA8, 0x4A74C4, 0x7E9DD8, 0xFFFFFF, 0xD3E0F8};
static const Theme NIGHT = {0x0F1626, 0x1B2540, 0x33415F, 0xEAF0FB, 0x9DABC6, 0x8FB2FF, 0xB2352D, 0x8A5A00, 0x1F7A4D, 0x2C5FC0, 0x1F4FA8,
    0xFF9A8F, 0x6FD09C, 0x0B1120, 0x202D4F, 0x2C3C68, 0xEAF0FB, 0x9DABC6};
Theme t;
C3D_RenderTarget *top_target, *low_target;
u32 down, held;
bool touching, tapped, dragged;
int tx, ty, start_x, start_y, last_y;
int awake = 3;
bool leaving; // the HOME menu or the power button asked us to stop

int64_t now(void) { return time(NULL); } // the console's clock is local time already
u32 rgba(uint32_t c, int alpha) { return C2D_Color32(c >> 16, c >> 8 & 255, c & 255, alpha); }
void box(int x, int y, int w, int h, uint32_t c) { C2D_DrawRectSolid(x, y, 0, w, h, rgba(c, 255)); }
void panel(int x, int y, int w, int h, uint32_t c) // with cut corners
{
    box(x + 2, y, w - 4, h, c);
    box(x + 1, y + 1, w - 2, h - 2, c);
    box(x, y + 2, w, h - 4, c);
}

void panel_over(int x, int y, int w, int h, uint32_t c, int alpha) // the same, seen through
{
    for (int i = 0; i < 2; i++) { // no point twice, or it would be darker there
        C2D_DrawRectSolid(x + 2 - i, y + i, 0, w - 4 + 2 * i, 1, rgba(c, alpha));
        C2D_DrawRectSolid(x + 2 - i, y + h - 1 - i, 0, w - 4 + 2 * i, 1, rgba(c, alpha));
    }
    C2D_DrawRectSolid(x, y + 2, 0, w, h - 4, rgba(c, alpha));
}

// ---- one turn of a screen's loop ----
bool tick(void)
{
    if (leaving || !aptMainLoop()) { leaving = true; return false; }
    hidScanInput();
    down = hidKeysDown(); held = hidKeysHeld();
    u32 up = hidKeysUp();
    tapped = false;
    if (down & KEY_TOUCH) {
        touchPosition p; hidTouchRead(&p);
        tx = start_x = p.px; ty = start_y = last_y = p.py; dragged = false; touching = true;
    } else if (held & KEY_TOUCH) {
        touchPosition p; hidTouchRead(&p);
        last_y = ty; tx = p.px; ty = p.py;
        if (abs(tx - start_x) > 8 || abs(ty - start_y) > 8) dragged = true;
    } else {
        last_y = ty;
        if (up & KEY_TOUCH) tapped = !dragged;
        touching = false;
    }
    if (down || held || up) awake = 3;
    static int64_t minute;
    if (now() / 20 != minute) { minute = now() / 20; awake = awake ? awake : 1; }
    return true;
}
bool begin(void) // false when nothing changed: the last picture stays and the battery rests
{
    if (!awake) { gspWaitForVBlank(); return false; }
    awake--;
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    text_frame();
    C2D_TargetClear(top_target, rgba(t.paper, 255));
    C2D_TargetClear(low_target, rgba(t.paper, 255));
    C2D_SceneBegin(top_target);
    return true;
}
void lower(void) { C2D_SceneBegin(low_target); }
void end(void) { if (text_crowded()) awake = 2; C3D_FrameEnd(0); }
void settle(void) { gspWaitForVBlank(); gspWaitForVBlank(); } // the GPU has finished with our pictures

bool inside(int x, int y, int w, int h, int px, int py) { return px >= x && px < x + w && py >= y && py < y + h; }
bool pressed(int x, int y, int w, int h) { return touching && !dragged && inside(x, y, w, h, start_x, start_y); }
bool hit(int x, int y, int w, int h) { return tapped && inside(x, y, w, h, start_x, start_y); }
uint32_t shade(uint32_t c) { return (c >> 1 & 0x7F7F7F) + (c >> 2 & 0x3F3F3F); }

// ---- icons and round shapes ----
static C3D_Tex shapes;
static const struct { uint8_t x, y, size; } PLACES[ICONS] = ICON_PLACES;
bool icons_start(void)
{
    FILE *f = fopen("romfs:/icons.bin", "rb");
    bool ok = f && C3D_TexInit(&shapes, ICONS_W, ICONS_H, GPU_A8) && fread(shapes.data, 1, shapes.size, f) == shapes.size;
    if (f) fclose(f);
    if (!ok) return false;
    C3D_TexSetFilter(&shapes, GPU_NEAREST, GPU_NEAREST);
    C3D_TexFlush(&shapes);
    return true;
}
void icons_stop(void) { C3D_TexDelete(&shapes); }
static void part(int which, int u, int v, int w, int h, int x, int y, uint32_t c)
{
    float left = PLACES[which].x + u, top = PLACES[which].y + v;
    Tex3DS_SubTexture sub = {w, h, left / ICONS_W, 1 - top / ICONS_H, (left + w) / ICONS_W, 1 - (top + h) / ICONS_H};
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, rgba(c, 255), 1);
    C2D_DrawImageAt((C2D_Image){&shapes, &sub}, x, y, 0, &tint, 1, 1);
}
void icon(int which, int x, int y, uint32_t c) { int s = PLACES[which].size; part(which, 0, 0, s, s, x - s / 2, y - s / 2, c); }
void rounded(int x, int y, int w, int h, uint32_t c)
{
    enum { R = 8 };
    if (w < 2 * R || h < 2 * R) { panel(x, y, w, h, c); return; }
    box(x + R, y, w - 2 * R, R, c);
    box(x, y + R, w, h - 2 * R, c);
    box(x + R, y + h - R, w - 2 * R, R, c);
    part(ICON_DISC_16, 0, 0, R, R, x, y, c);
    part(ICON_DISC_16, R, 0, R, R, x + w - R, y, c);
    part(ICON_DISC_16, 0, R, R, R, x, y + h - R, c);
    part(ICON_DISC_16, R, R, R, R, x + w - R, y + h - R, c);
}

// ---- words ----
bool turned(void) { return settings.language == IN_ARABIC; }
int from_start(int x, int width, int w) { return turned() ? w - x - width : x; }
void words(const char *text, int x, int y, int px, uint32_t c, bool bold, int align, int max)
{
    while (max && px > 11 && label_width(text, px, bold) > max) px--; // smaller letters before it is cut
    label(text, x, y - label_height(px, bold) / 2, px, c, bold, align, max);
}
void start_words(const char *text, int x, int y, int px, uint32_t c, bool bold, int max, int w) { words(text, from_start(x, 0, w), y, px, c, bold, turned() ? TEXT_RIGHT : TEXT_LEFT, max); }
void end_words(const char *text, int x, int y, int px, uint32_t c, bool bold, int max, int w) { words(text, turned() ? x : w - x, y, px, c, bold, turned() ? TEXT_LEFT : TEXT_RIGHT, max); }
int wrapped(const char *text, int x, int y, int w, int px, uint32_t c, int align)
{
    Run r = {.kind = RUN_TEXT, .align = align, .size = 1, .color = NO_COLOR, .text = (char *)text};
    Page page = {&r, 1, 1};
    Layout l = layout_make(&page, w, px, 10);
    layout_draw(&l, x, y, -100, SCREEN_H + 100, c, false);
    int h = l.height;
    layout_free(&l); // it holds no pictures, so the GPU does not need it
    return h;
}

// ---- what the pages are made of ----
void badge(char key, int x, int y, uint32_t c, uint32_t ink)
{
    char text[2] = {key, 0};
    icon(ICON_DISC_18, x, y, c);
    words(text, x, y, 12, ink, true, TEXT_CENTER, 0);
}
bool big_button(int x, int y, int w, int h, char key, const char *text, bool strong)
{
    uint32_t c = strong ? t.pick : t.panel, ink = strong ? 0xFFFFFF : t.ink;
    rounded(x, y, w, h, pressed(x, y, w, h) ? shade(c) : c);
    int px = 18;
    while (px > 11 && label_width(text, px, true) > w - 48) px--;
    int wide = label_width(text, px, true), left = x + (w - wide - 26) / 2;
    badge(key, turned() ? left + wide + 17 : left + 9, y + h / 2, ink, c);
    words(text, turned() ? left : left + 26, y + h / 2, px, ink, true, TEXT_LEFT, w - 48);
    return hit(x, y, w, h);
}
void ground(const char *title)
{
    box(0, 0, TOP_W, SCREEN_H, t.ground);
    start_words(title, 20, 22, 19, t.on_ground, true, 300, TOP_W);
}
void stack(int x, int y, int w, int h)
{
    rounded(x + (turned() ? 0 : 16), y - 10, w - 16, h, t.back1);
    rounded(x + (turned() ? 4 : 8), y - 5, w - 12, h, t.back2);
    rounded(x, y, w, h, t.panel);
}
void hints(const char *const *texts, const char *keys, int end)
{
    for (int i = 0, x = 20; keys[i]; i++) {
        badge(keys[i], from_start(x + 9, 0, TOP_W), 220, t.on_ground, t.ground);
        int room = end - x - 23;
        if (room < 20) break;
        start_words(texts[i], x + 23, 220, 13, t.on_ground, true, room, TOP_W);
        x += 23 + label_width(texts[i], 13, true) + 14;
    }
}
bool header(const char *title)
{
    box(0, 0, LOW_W, 40, t.panel);
    box(0, 39, LOW_W, 1, t.line);
    int x = from_start(0, 48, LOW_W);
    if (pressed(x, 0, 48, 40)) box(x, 0, 48, 39, t.line);
    icon(turned() ? ICON_RIGHT : ICON_LEFT, x + 24, 20, t.ink);
    start_words(title, 50, 20, 17, t.ink, true, 190, LOW_W);
    return hit(x, 0, 48, 40);
}

static int most(int count, int h, int room) { return count * h > room ? count * h - room : 0; }
int list_drag(int scroll, int count, int h, int y, int room)
{
    if (touching && dragged && inside(0, y, LOW_W, room, start_x, start_y)) scroll += last_y - ty;
    if (scroll > most(count, h, room)) scroll = most(count, h, room);
    return scroll < 0 ? 0 : scroll;
}
int list_show(int scroll, int at, int h, int room)
{
    if (at * h < scroll) scroll = at * h;
    if ((at + 1) * h > scroll + room) scroll = (at + 1) * h - room;
    return scroll;
}
void list_bar(int scroll, int count, int h, int y, int room)
{
    if (count * h <= room) return;
    int bar = room * room / (count * h);
    if (bar < 14) bar = 14;
    box(from_start(LOW_W - 4, 3, LOW_W), y + (room - bar) * scroll / most(count, h, room), 3, bar, t.faint);
}
bool list_hit(int y, int h, int top, int room) { return tapped && start_y >= top && start_y < top + room && inside(0, y, LOW_W, h, start_x, start_y); }
void set_theme(void) { t = settings.dark ? NIGHT : LIGHT; awake = 3; }

