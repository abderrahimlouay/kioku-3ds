// The two screens, touch, and the few shapes every page is made of.
#include <stdlib.h>
#include <time.h>
#include "screen.h"

static const Theme LIGHT = {0xF4F6F9, 0xFFFFFF, 0xDCE1E8, 0x1A212C, 0x667180, 0x2866D2, 0xCF4640, 0xB8741A, 0x2E8B51, 0x2F78BF};
static const Theme NIGHT = {0x14181F, 0x1F252F, 0x333B48, 0xE8ECF2, 0x98A3B3, 0x5B93F0, 0xD6544E, 0xBD7D27, 0x38995C, 0x3D87CF};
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
static bool pressed(int x, int y, int w, int h) { return touching && !dragged && inside(x, y, w, h, start_x, start_y); }
bool hit(int x, int y, int w, int h) { return tapped && inside(x, y, w, h, start_x, start_y); }
uint32_t shade(uint32_t c) { return (c >> 1 & 0x7F7F7F) + (c >> 2 & 0x3F3F3F); }
bool button(int x, int y, int w, int h, const char *text, const char *under, uint32_t color, uint32_t ink)
{
    panel(x, y, w, h, pressed(x, y, w, h) ? shade(color) : color);
    if (under) { label(text, x + w / 2, y + h / 2 - 20, 15, ink, true, TEXT_CENTER, w - 6); label(under, x + w / 2, y + h / 2 + 2, 12, ink, false, TEXT_CENTER, w - 4); }
    else {
        int px = 14; // a long word gets smaller letters before it is cut
        while (px > 11 && label_width(text, px, true) > w - 6) px--;
        label(text, x + w / 2, y + h / 2 - 10 + (14 - px) / 2, px, ink, true, TEXT_CENTER, w - 4);
    }
    return hit(x, y, w, h);
}
bool quiet_button(int x, int y, int w, int h, const char *text) { return button(x, y, w, h, text, NULL, t.line, t.ink); }
void set_theme(void) { t = settings.dark ? NIGHT : LIGHT; awake = 3; }

