#include <arpa/inet.h>
#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "screen.h"

u32 __stacksize__ = 256 * 1024;
u32 __ctru_linear_heap_size = 14 * 1024 * 1024; // the rest is ordinary memory, for SQLite and pictures

#define FOLDER "sdmc:/3ds/kioku"

// ---- questions to the user ----
static void message(const char *title, const char *text)
{
    Run runs[17];
    char lines[700], *line = lines;
    Page page = {runs, 0, 17};
    snprintf(lines, sizeof lines, "%s", text);
    while (line && page.count < 17) { // each line has a direction of its own
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (page.count) runs[page.count++] = (Run){.kind = RUN_BREAK, .align = ALIGN_CENTER, .size = 1, .color = NO_COLOR, .text = ""};
        runs[page.count++] = (Run){.kind = RUN_TEXT, .align = ALIGN_CENTER, .size = 1, .color = NO_COLOR, .text = line};
        line = next;
    }
    Layout l = layout_make(&page, TOP_W - 64, 16, 10);
    if (l.height > 160) { layout_free(&l); l = layout_make(&page, TOP_W - 64, 13, 10); }
    int h = l.height + 24 < 110 ? 110 : l.height + 24 > 176 ? 176 : l.height + 24;
    awake = 3;
    while (tick()) {
        bool done = down & (KEY_A | KEY_B | KEY_START);
        if (begin()) {
            ground(title);
            stack(20, 56, TOP_W - 40, h);
            layout_draw(&l, 32, 56 + (h - l.height) / 2, 0, SCREEN_H, t.ink, settings.dark);
            lower();
            done |= big_button(40, 84, 240, 64, 'A', "OK", true);
            end();
        }
        if (done) break;
    }
    layout_free(&l);
    awake = 3;
}

static int choose(const char *title, const char *const *options, int count, int at) // -1 when they go back
{
    int scroll = 0, picked = -2;
    const int H = 40, Y = 40, ROOM = 200;
    scroll = list_show(0, at, H, ROOM);
    awake = 3;
    while (picked == -2 && tick()) {
        if (down & (KEY_DOWN | KEY_UP)) { at = (at + (down & KEY_DOWN ? 1 : count - 1)) % count; scroll = list_show(scroll, at, H, ROOM); }
        scroll = list_drag(scroll, count, H, Y, ROOM);
        if (down & KEY_A) picked = at;
        if (down & KEY_B) picked = -1;
        if (begin()) {
            const char *const HINTS[] = {_("Choose"), _("Back")};
            ground("Kioku");
            stack(20, 56, TOP_W - 40, 132);
            words(title, TOP_W / 2, 122, 20, t.ink, true, TEXT_CENTER, TOP_W - 70);
            hints(HINTS, "AB", TOP_W - 20);
            lower();
            for (int i = 0; i < count; i++) {
                int y = Y + i * H - scroll;
                if (y + H <= Y || y >= SCREEN_H) continue;
                bool on = i == at;
                if (on) box(0, y, LOW_W, H, t.pick); else box(0, y + H - 1, LOW_W, 1, t.line);
                start_words(options[i], 16, y + H / 2, 15, on ? 0xFFFFFF : t.ink, on, LOW_W - 32, LOW_W);
                if (list_hit(y, H, Y, ROOM)) picked = i;
            }
            list_bar(scroll, count, H, Y, ROOM);
            if (header(title)) picked = -1;
            end();
        }
    }
    awake = 3;
    return picked < 0 ? -1 : picked;
}
static int pick(const char *title, const char *const *options, int count) // choose among words of ours
{
    const char *words[8];
    for (int i = 0; i < count; i++) words[i] = _(options[i]);
    return choose(title, words, count, 0);
}
static bool sure(const char *title)
{
    static const char *const OPTIONS[] = {"No, keep it", "Yes, delete it"};
    return pick(title, OPTIONS, 2) == 1;
}

static void to_html(const char *text, Str *out)
{
    out->n = 0;
    str_add(out, "", 0);
    for (; *text; text++) if (*text == '\n') str_puts(out, "<br>"); else str_putc(out, *text);
}

// ---- studying ----
static const int SIZES[] = {16, 20, 25, 32};
enum { CARD_X = 24, CARD_Y = 15, CARD_W = 352, CARD_H = 213, CARD_ROOM = CARD_H - 16 }; // the card that is studied
typedef struct { Card card, next[4]; CardText text; Layout layout; bool shown, open; int scroll; int64_t since; char *sounds[8]; int sound_count; char wait[4][16]; } Face;

static void face_side(Face *f, bool answer)
{
    Page page;
    if (f->layout.mark_count) settle();
    layout_free(&f->layout);
    for (int i = 0; i < f->sound_count; i++) free(f->sounds[i]);
    f->sound_count = 0;
    html_parse(answer ? f->text.answer : f->text.question, f->text.css, &page);
    f->layout = layout_make(&page, CARD_W, SIZES[settings.text_size], 184);
    for (int i = 0; i < page.count; i++) if (page.runs[i].kind == RUN_SOUND && f->sound_count < 8) f->sounds[f->sound_count++] = strdup(page.runs[i].text);
    page_free(&page);
    f->shown = answer;
    f->scroll = 0;
    int most = f->layout.height - CARD_ROOM;
    if (answer && most > 0 && f->layout.answer > 0) f->scroll = f->layout.answer < most ? f->layout.answer : most;
    if (settings.autoplay) audio_play(f->sounds, f->sound_count); else audio_silence();
    awake = 3;
}
static void face_close(Face *f)
{
    if (!f->open) return;
    if (f->layout.mark_count) settle();
    layout_free(&f->layout);
    for (int i = 0; i < f->sound_count; i++) free(f->sounds[i]);
    f->sound_count = 0;
    card_text_free(&f->text);
    f->open = false;
}
static bool face_open(Face *f, const Card *card)
{
    face_close(f);
    f->card = *card;
    if (!card_text(card->id, &f->text)) { card_text_free(&f->text); return false; }
    f->open = true;
    Schedule s = {settings.retention / 100.0, {60, 600}, 600, 36500, true};
    f->since = now();
    schedule(&s, card, f->since, f->next);
    for (int i = 0; i < 4; i++) interval_text(&f->next[i], f->since, f->wait[i], sizeof f->wait[i]);
    face_side(f, false);
    return true;
}

static void from_html(char *text) // line breaks only: the rest of the HTML is shown as it is
{
    char *out = text;
    for (const char *p = text; *p; ) {
        int n = !strncmp(p, "<br>", 4) ? 4 : !strncmp(p, "<br/>", 5) ? 5 : !strncmp(p, "<br />", 6) ? 6 : 0;
        if (n) { *out++ = '\n'; p += n; } else *out++ = *p++;
    }
    *out = 0;
}
static void edit_note(int64_t note)
{
    char **names, **values;
    int count = note_fields(note, &names, &values), at = count ? choose(_("Edit which field?"), (const char *const *)names, count, 0) : -1;
    if (at >= 0) {
        if (strlen(values[at]) > 2900) message(_("Too long"), _("This field is too long to edit here. Edit it in Anki and import the deck again."));
        else {
            char *text = malloc(3000);
            if (text) {
                snprintf(text, 3000, "%s", values[at]);
                from_html(text);
                Str html = {0};
                if (type_text(names[at], text, 3000)) { to_html(text, &html); note_set_field(note, at, html.p); }
                str_free(&html);
                free(text);
            }
        }
    }
    fields_free(names, values, count);
}

static void study_card(int part, int whole) // the card, the one under it, and how far they have come
{
    box(0, 0, TOP_W, 5, t.line);
    if (whole > 0) { int w = TOP_W * part / whole; box(turned() ? TOP_W - w : 0, 0, w, 5, t.accent); }
    rounded(20, 207, TOP_W - 40, 28, t.line);
    rounded(12, CARD_Y, TOP_W - 24, CARD_H, t.panel);
}
static void clip(int top, int bottom) // of the upper screen, which lies on its side in memory
{
    C2D_Flush();
    if (bottom > top) C3D_SetScissor(GPU_SCISSOR_NORMAL, SCREEN_H - bottom, 0, SCREEN_H - top, TOP_W);
    else C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}
static void draw_face(const Face *f)
{
    int h = f->layout.height, room = CARD_ROOM, top = CARD_Y + 8, y = h < room ? top + (room - h) / 2 : top - f->scroll;
    if (h > room) clip(CARD_Y + 2, CARD_Y + CARD_H - 2);
    layout_draw(&f->layout, CARD_X, y, 0, SCREEN_H, t.ink, settings.dark);
    if (h > room) {
        clip(0, 0);
        int bar = room * room / h;
        if (bar < 16) bar = 16;
        box(TOP_W - 18, top + (room - bar) * f->scroll / (h - room), 3, bar, t.faint);
    }
}

static void counts(int fresh, int learning, int due)
{
    char b[16];
    int numbers[] = {fresh, learning, due}, x = 10;
    uint32_t colors[] = {t.accent, t.again_ink, t.good_ink};
    for (int i = 0; i < 3; i++) {
        snprintf(b, sizeof b, "%d", numbers[i]);
        end_words(b, x, 22, 16, numbers[i] ? colors[i] : t.faint, true, 0, LOW_W);
        x += label_width(b, 16, true) + 12;
    }
}
static bool tool(int place, int which, bool on)
{
    int x = from_start(6 + place * 40, 36, LOW_W);
    rounded(x, 6, 36, 32, pressed(x, 6, 36, 32) ? shade(t.panel) : t.panel);
    icon(which, x + 18, 22, on ? t.ink : t.line);
    return hit(x, 6, 36, 32);
}
static bool rate(int x, int y, int w, int h, char key, const char *name, const char *wait, uint32_t c)
{
    c = pressed(x, y, w, h) ? shade(c) : c;
    rounded(x, y, w, h, c);
    badge(key, x + w / 2, y + h / 2 - 22, 0xFFFFFF, c);
    words(name, x + w / 2, y + h / 2 + 1, 17, 0xFFFFFF, true, TEXT_CENTER, w - 8);
    words(wait, x + w / 2, y + h / 2 + 23, 13, 0xFFFFFF, false, TEXT_CENTER, w - 8);
    return hit(x, y, w, h);
}
static void done_screen(const char *name, bool learning, const Stats *s) // both screens
{
    box(0, 0, TOP_W, SCREEN_H, t.ground);
    int x = from_start(38, 92, TOP_W), d = turned() ? -1 : 1;
    rounded(x + 11 + 8 * d, 68, 70, 82, t.back1);
    rounded(x + 11, 75, 70, 82, t.back2);
    rounded(x + 11 - 8 * d, 82, 70, 82, t.panel);
    icon(ICON_TICK_BIG, x + 46 - 8 * d, 123, t.good_ink);
    start_words(_("Done for now"), 152, 84, 28, t.on_ground, true, 232, TOP_W);
    start_words(name, 152, 113, 15, t.soft, true, 232, TOP_W);
    wrapped(learning ? _("Some cards come back later today.") : _("Come back tomorrow for the next cards."), from_start(152, 232, TOP_W), 128, 232, 15, t.on_ground, turned() ? ALIGN_RIGHT : ALIGN_LEFT);
    lower();
    start_words(_("Today"), 12, 20, 16, t.ink, true, 0, LOW_W);
    const char *const NAMES[] = {"answers", "minutes", "days in a row"};
    int numbers[] = {s->today, s->minutes, s->streak};
    for (int i = 0; i < 3; i++) {
        char b[16];
        int left = from_start(10 + i * 101, 98, LOW_W);
        rounded(left, 38, 98, 78, t.panel);
        snprintf(b, sizeof b, "%d", numbers[i]);
        words(b, left + 49, 68, 28, t.ink, true, TEXT_CENTER, 90);
        words(numbers[i] == 1 ? i == 0 ? _("answer") : i == 1 ? _("minute") : _("day in a row") : _(NAMES[i]), left + 49, 97, 13, t.faint, false, TEXT_CENTER, 92);
    }
}

static void study_screen(int64_t deck, const char *name)
{
    Study s = {0};
    Face f = {0};
    Card c;
    int fresh = 0, learning = 0, due = 0, answered = 0;
    Stats today;
    bool counted = false;
    study_begin(&s, deck, now());
    bool any = study_next(&s, now(), &c) && face_open(&f, &c);
    study_counts(&s, now(), &fresh, &learning, &due);
    awake = 3;
    while (tick()) {
        if (any) counted = false;
        else if (!counted) { stats_load(&today, now()); counted = true; awake = 3; }
        enum { NOTHING, SHOW, ANSWER, UNDO, MENU, PLAY, LEAVE } act = NOTHING;
        int rating = 0;
        if (down & KEY_START) act = LEAVE;
        if (down & KEY_L) act = UNDO;
        if (any) {
            int most = f.layout.height - CARD_ROOM, before = f.scroll;
            circlePosition p;
            hidCircleRead(&p);
            if (abs(p.dy) > 25) { f.scroll -= p.dy / 20; awake = 3; }
            if (held & KEY_DDOWN) f.scroll += 5;
            if (held & KEY_DUP) f.scroll -= 5;
            if (f.scroll > most) f.scroll = most;
            if (f.scroll < 0) f.scroll = 0;
            if (before != f.scroll) awake = 3;
            if (down & KEY_R) act = PLAY;
            if (down & KEY_SELECT) act = MENU;
            if (!f.shown) { if (down & (KEY_A | KEY_B | KEY_X | KEY_Y)) act = SHOW; }
            else {
                rating = down & KEY_A ? GOOD : down & KEY_B ? AGAIN : down & KEY_X ? EASY : down & KEY_Y ? HARD : 0;
                if (rating) act = ANSWER;
            }
        } else if (down & (KEY_A | KEY_B)) act = LEAVE;
        if (begin()) {
            if (any) {
                study_card(answered, answered + fresh + learning + due);
                draw_face(&f);
                lower();
                if (tool(0, turned() ? ICON_RIGHT : ICON_LEFT, true)) act = LEAVE;
                if (tool(1, ICON_UNDO, s.undo)) act = UNDO;
                if (tool(2, ICON_MORE, true)) act = MENU;
                if (f.sound_count && tool(3, ICON_SOUND, true)) act = PLAY;
                counts(fresh, learning, due);
                if (!f.shown) {
                    rounded(6, 44, LOW_W - 12, 190, pressed(6, 44, LOW_W - 12, 190) ? shade(t.pick) : t.pick);
                    words(_("Show answer"), LOW_W / 2, 130, 24, 0xFFFFFF, true, TEXT_CENTER, LOW_W - 30);
                    words(_("Touch here, or press A, B, X or Y"), LOW_W / 2, 158, 13, 0xFFFFFF, false, TEXT_CENTER, LOW_W - 30);
                    if (hit(6, 44, LOW_W - 12, 190)) act = SHOW;
                } else { // they lie as the buttons of the console do
                    static const char *const NAMES[] = {"Again", "Hard", "Good", "Easy"};
                    static const struct { int x, y, w, h; char key; } PAD[] = {{104, 142, 112, 92, 'B'}, {6, 44, 92, 190, 'Y'}, {222, 44, 92, 190, 'A'}, {104, 44, 112, 92, 'X'}};
                    const uint32_t colors[] = {t.again, t.hard, t.good, t.easy};
                    for (int i = 0; i < 4; i++)
                        if (rate(PAD[i].x, PAD[i].y, PAD[i].w, PAD[i].h, PAD[i].key, _(NAMES[i]), f.wait[i], colors[i])) { act = ANSWER; rating = i + 1; }
                }
            } else {
                done_screen(name, learning, &today);
                if (s.undo && big_button(10, 124, LOW_W - 20, 42, 'L', _("Undo"), false)) act = UNDO;
                if (big_button(10, 174, LOW_W - 20, 56, 'A', _("Back to decks"), true)) act = LEAVE;
            }
            end();
        }
        bool next = false;
        if (act == LEAVE) break;
        if (act == SHOW) face_side(&f, true);
        if (act == PLAY) audio_play(f.sounds, f.sound_count);
        if (act == ANSWER) {
            int64_t took = now() - f.since;
            // Counted from when they answer, not from when the card appeared.
            Schedule o = {settings.retention / 100.0, {60, 600}, 600, 36500, true};
            schedule(&o, &f.card, now(), f.next);
            if (!study_answer(&s, &f.card, &f.next[rating - 1], rating, now(), took < 0 ? 0 : took > 60 ? 60 : (int)took)) message(_("Not saved"), store_error());
            else answered++;
            next = true;
        }
        if (act == UNDO && s.undo) {
            int64_t id = study_undo(&s);
            if (id && answered) answered--;
            if (id && card_load(id, &c)) any = face_open(&f, &c);
            study_counts(&s, now(), &fresh, &learning, &due);
        }
        if (act == MENU) {
            static const char *const OPTIONS[] = {"Edit this note", "Skip until tomorrow", "Never show this card again", "Delete this note", "About this card"};
            int64_t note = f.card.note;
            switch (pick(_("This card"), OPTIONS, 5)) {
            case 0: edit_note(note); if (card_load(f.card.id, &c)) any = face_open(&f, &c); break;
            case 1: note_bury(note, now()); study_drop(&s, now()); next = true; break;
            case 2: card_suspend(f.card.id); study_drop(&s, now()); next = true; break;
            case 3: if (sure(_("Delete this note and all its cards?"))) { note_delete(note); study_drop(&s, now()); next = true; } break;
            case 4: {
                char b[500], when[40];
                snprintf(when, sizeof when, "%s", _("never"));
                time_t last = f.card.last;
                if (last) strftime(when, sizeof when, "%d/%m/%Y", gmtime(&last));
                snprintf(b, sizeof b, _("Seen %d times, forgotten %d times. Last seen: %s. Memory lasts about %.1f days. Difficulty %.1f of 10."),
                    f.card.reps, f.card.lapses, when, f.card.stability, f.card.difficulty);
                message(_("About this card"), b);
            }
            }
            awake = 3;
        }
        // While waiting, a card in learning may become due.
        if (!any && !next && now() % 5 == 0 && learning) { if (study_next(&s, now(), &c)) next = true; }
        if (next) {
            any = study_next(&s, now(), &c) && face_open(&f, &c);
            if (!any) { face_close(&f); audio_silence(); }
            study_counts(&s, now(), &fresh, &learning, &due);
            awake = 3;
        }
    }
    audio_silence();
    face_close(&f);
    study_end(&s);
    awake = 3;
}

// ---- importing and exporting ----
static struct { const char *path, *name; int64_t deck; bool export; ImportResult result; ExportResult written; volatile bool done; bool ok; char stage[40]; volatile int at, total; } job;
static void job_progress(const char *stage, int at, int total) { snprintf(job.stage, sizeof job.stage, "%s", stage); job.at = at; job.total = total; }
static void job_work(void *unused)
{
    (void)unused;
    job.ok = job.export ? export_file(job.path, FOLDER "/export.tmp", job.deck, now(), &job.written, job_progress)
        : import_file(job.path, FOLDER "/import.tmp", now(), &job.result, job_progress);
    job.done = true;
}
static void job_run(void)
{
    static const char *const NAMES[] = {"Unpacking", "Notes", "Cards", "Pictures and sounds", "Saving", "Notes", "Cards", "Answers", "Saving", "Packing"};
    const char *dot = strrchr(job.name, '.');
    bool package = job.export || (dot && (!strcasecmp(dot, ".apkg") || !strcasecmp(dot, ".colpkg")));
    const char *const *steps = job.export ? NAMES + 5 : package ? NAMES : NAMES + 2; // a text file has cards only
    int count = package ? 5 : 1;
    strcpy(job.stage, "Opening");
    aptSetHomeAllowed(false);
    aptSetSleepAllowed(false);
    Thread worker = threadCreate(job_work, NULL, 256 * 1024, 0x31, -2, false);
    if (!worker) job_work(NULL);
    while (!job.done) {
        awake = 1;
        gspWaitForVBlank(); // leaves the processor to the work
        gspWaitForVBlank();
        if (!begin()) continue;
        int at = job.at, total = job.total, step = -1;
        char b[60], stage[40];
        snprintf(stage, sizeof stage, "%s", job.stage);
        if (at > total) at = total;
        for (int i = 0; i < count; i++) if (!strcmp(stage, steps[i])) step = i;
        ground(job.export ? _("Exporting") : _("Importing"));
        stack(20, 56, TOP_W - 40, 132);
        start_words(job.name, 38, 84, 20, t.ink, true, 324, TOP_W);
        snprintf(b, sizeof b, "%d%%", total > 0 ? (int)(100LL * at / total) : 0);
        start_words(b, 38, 128, 34, t.accent, true, 0, TOP_W);
        panel(38, 158, 324, 12, t.line);
        if (total > 0 && at > 0) { int w = 6 + (int)(318LL * at / total); panel(from_start(38, w, TOP_W), 158, w, 12, t.accent); }
        start_words(_("Please keep the console on."), 20, 214, 13, t.on_ground, true, 360, TOP_W);
        lower();
        for (int i = 0; i < count; i++) {
            int y = 40 + i * 36, x = from_start(28, 0, LOW_W);
            icon(ICON_DISC_18, x, y, i < step ? t.good : i == step ? t.accent : t.line);
            if (i < step) icon(ICON_TICK_SMALL, x, y, 0xFFFFFF); else icon(ICON_DISC_14, x, y, t.panel);
            start_words(_(steps[i]), 48, y, 16, i <= step ? t.ink : t.faint, i == step, 170, LOW_W);
            if (i == step && total > 0 && total < 1000000 && strcmp(stage, "Saving") && strcmp(stage, "Unpacking") && package && !job.export) {
                snprintf(b, sizeof b, "%d / %d", at, total);
                end_words(b, 16, y, 13, t.faint, false, 0, LOW_W);
            }
        }
        end();
    }
    if (worker) { threadJoin(worker, U64_MAX); threadFree(worker); }
    aptSetHomeAllowed(true);
    aptSetSleepAllowed(true);
}
static void import_run(const char *path)
{
    memset(&job, 0, sizeof job);
    job.path = path;
    job.name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    job_run();
    char b[600], more[120] = "";
    ImportResult *r = &job.result;
    if (r->progress) snprintf(more, sizeof more, _(" Newer progress for %d cards."), r->progress);
    if (job.ok) {
        int n = snprintf(b, sizeof b, _("%d new cards, %d notes updated, %d pictures and sounds."), r->cards, r->updated, r->media);
        snprintf(b + n, sizeof b - n, "%s%s", more, r->media ? _(" Keep the file on the SD card: the pictures and sounds are read from it.") : "");
    }
    message(job.ok ? _("Imported") : _("Could not import"), job.ok ? b : _(r->message));
}

static void export_run(int64_t deck, const char *name) // deck 0: everything
{
    char path[420], clean[80], b[600];
    size_t n = 0;
    // As many whole letters as fit, without those a file name cannot have.
    for (const char *p = name; *p; ) {
        uint32_t code;
        int size = utf8_get(p, strlen(p), &code);
        if (n + size >= sizeof clean) break;
        if (code < 32 || strchr("\\/:*?\"<>|.", (int)code)) clean[n++] = '_';
        else { memcpy(clean + n, p, size); n += size; }
        p += size;
    }
    clean[n] = 0;
    mkdir(FOLDER "/to-anki", 0777);
    snprintf(path, sizeof path, FOLDER "/to-anki/%s.apkg", clean);
    memset(&job, 0, sizeof job);
    job.path = path; job.name = name; job.deck = deck; job.export = true;
    job_run();
    if (job.ok) {
        int at = snprintf(b, sizeof b, _("%d cards and %d answers are in this file on the SD card:"), job.written.cards, job.written.answers);
        snprintf(b + at, sizeof b - at, "\n3ds/kioku/to-anki/%s.apkg\n%s", clean, _("On the computer, open it with the Kioku add-on for Anki."));
    }
    message(job.ok ? _("Ready for Anki") : _("Could not export"), job.ok ? b : _(job.written.message));
}

typedef struct { char *path; const char *name; int size; } Found;
static int by_file(const void *a, const void *b) { return strcasecmp(((const Found *)a)->name, ((const Found *)b)->name); }
static int find_files(Found **out)
{
    static const char *const PLACES[] = {FOLDER, FOLDER "/decks", "sdmc:", "sdmc:/anki", "sdmc:/Download", "sdmc:/downloads"};
    Found *f = NULL;
    int n = 0;
    for (int i = 0; i < 6; i++) {
        DIR *d = opendir(i == 2 ? "sdmc:/" : PLACES[i]);
        for (struct dirent *e; d && (e = readdir(d)); ) {
            const char *dot = strrchr(e->d_name, '.');
            if (!dot || e->d_name[0] == '.') continue;
            bool deck = !strcasecmp(dot, ".apkg") || !strcasecmp(dot, ".colpkg"), text = !strcasecmp(dot, ".txt") || !strcasecmp(dot, ".csv") || !strcasecmp(dot, ".tsv");
            if (!deck && !(text && i < 2)) continue;
            Found *more = realloc(f, (n + 1) * sizeof *f);
            if (!more) break;
            f = more;
            size_t size = strlen(PLACES[i]) + strlen(e->d_name) + 2;
            char *path = malloc(size);
            if (!path) break;
            snprintf(path, size, "%s/%s", PLACES[i], e->d_name);
            struct stat s = {0};
            stat(path, &s);
            f[n++] = (Found){path, path + strlen(PLACES[i]) + 1, (int)(s.st_size / 1024)};
        }
        if (d) closedir(d);
    }
    if (n) qsort(f, n, sizeof *f, by_file);
    *out = f;
    return n;
}
// Decks through the browser of a computer or phone. True when they want to import the last one that came in.
static bool wifi_screen(char *path, size_t size)
{
    static Web w;
    char address[60];
    u32 status = 0;
    bool wanted = false, on = false;
    void *memory = memalign(0x1000, 0x100000);
    if (R_SUCCEEDED(acInit())) { ACU_GetWifiStatus(&status); acExit(); }
    bool network = memory && R_SUCCEEDED(socInit(memory, 0x100000));
    struct in_addr ip = {.s_addr = network ? gethostid() : 0};
    const int PORT = 8080;
    if (network && status && ip.s_addr) on = web_start(&w, PORT, 1000 + (int)((svcGetSystemTick() ^ (u64)osGetTime() * 7919) % 9000), FOLDER "/decks", FOLDER "/to-anki");
    if (on) {
        snprintf(address, sizeof address, "http://%s:%d/%d", inet_ntoa(ip), PORT, w.code);
        aptSetHomeAllowed(false);
        aptSetSleepAllowed(false);
        awake = 3;
        int64_t drawn = -1;
        while (!wanted && !w.stopped && tick()) {
            web_step(&w);
            if (w.receiving && w.at / 200000 != drawn) { drawn = w.at / 200000; awake = 2; }
            if (w.changed) { w.changed = false; drawn = -1; awake = 3; }
            bool ready = w.files && !w.receiving, back = down & (KEY_B | KEY_START);
            if (ready && down & KEY_A) wanted = true;
            // While a file comes in, no time is lost waiting for the screen.
            if (w.receiving && !awake && !back) { svcSleepThread(1000000); continue; }
            if (begin()) {
                ground(_("Decks over Wi-Fi"));
                stack(20, 56, TOP_W - 40, 148);
                words(_("On a computer or phone on the same Wi-Fi,"), TOP_W / 2, 78, 14, t.faint, false, TEXT_CENTER, 336);
                words(_("open this address in the browser:"), TOP_W / 2, 98, 14, t.faint, false, TEXT_CENTER, 336);
                words(address, TOP_W / 2, 126, 20, t.accent, true, TEXT_CENTER, 340);
                if (w.receiving) {
                    words(w.name, TOP_W / 2, 158, 14, t.ink, false, TEXT_CENTER, 320);
                    panel(60, 176, 280, 12, t.line);
                    if (w.at) panel(60, 176, 4 + (int)(276 * w.at / w.total), 12, t.accent);
                } else if (w.files) {
                    words(_("Received:"), TOP_W / 2, 158, 14, t.good_ink, true, TEXT_CENTER, 0);
                    words(w.name, TOP_W / 2, 180, 14, t.ink, false, TEXT_CENTER, 320);
                }
                lower();
                if (ready && big_button(20, 40, LOW_W - 40, 76, 'A', _("Import it now"), true)) wanted = true;
                if (big_button(20, ready ? 130 : 86, LOW_W - 40, 64, 'B', _("Back"), false)) back = true;
                end();
            }
            if (back) break;
        }
        if (wanted) snprintf(path, size, FOLDER "/decks/%s", w.name);
        bool stopped = w.stopped;
        web_stop(&w);
        aptSetHomeAllowed(true);
        aptSetSleepAllowed(true);
        if (stopped) message(_("Closed"), _("Someone on this Wi-Fi tried many wrong addresses, so the connection was closed."));
    }
    if (network) socExit();
    free(memory);
    if (!on) message(_("No Wi-Fi"), _("Connect the console to the Internet in the System Settings, then try again."));
    awake = 3;
    return wanted;
}
static void size_text(char *b, size_t size, int kb)
{
    if (kb < 1024) snprintf(b, size, _("%d KB"), kb ? kb : 1); else snprintf(b, size, _("%.1f MB"), kb / 1024.0);
}
static void import_screen(void)
{
    Found *files;
    int n = find_files(&files), at = n ? 1 : 0, scroll = 0, picked = -2; // 0 is Wi-Fi, the files follow
    const int H = 38, Y = 126, ROOM = SCREEN_H - Y;
    awake = 3;
    while (picked == -2 && tick()) {
        if (down & (KEY_DOWN | KEY_UP)) {
            at = (at + (down & KEY_DOWN ? 1 : n)) % (n + 1);
            if (at) scroll = list_show(scroll, at - 1, H, ROOM);
        }
        scroll = list_drag(scroll, n, H, Y, ROOM);
        if (down & KEY_A) picked = at;
        if (down & (KEY_B | KEY_START)) picked = -1;
        if (begin()) {
            char b[40];
            const char *const HINTS[] = {at ? _("Import this file") : _("Choose"), _("Back")};
            int align = turned() ? ALIGN_RIGHT : ALIGN_LEFT;
            ground(_("Import a deck"));
            stack(20, 56, TOP_W - 40, 132);
            if (at) {
                const Found *f = &files[at - 1];
                char folder[60];
                snprintf(folder, sizeof folder, "SD:%.*s", (int)(f->name - f->path - 5), f->path + 5);
                size_text(b, sizeof b, f->size);
                start_words(f->name, 38, 83, 21, t.ink, true, 324, TOP_W);
                start_words(_("Size"), 38, 112, 14, t.faint, false, 66, TOP_W);
                start_words(b, 108, 112, 14, t.ink, true, 250, TOP_W);
                start_words(_("Folder"), 38, 134, 14, t.faint, false, 66, TOP_W);
                start_words(folder, 108, 134, 14, t.ink, true, 250, TOP_W);
                start_words(_("Decks you already have keep their progress."), 38, 165, 13, t.faint, false, 324, TOP_W);
            } else {
                start_words(_("Receive over Wi-Fi"), 38, 83, 21, t.ink, true, 324, TOP_W);
                wrapped(_("The console shows an address. Open it on a phone or computer and choose your decks there."), 38, 104, 324, 14, t.faint, align);
            }
            hints(HINTS, "AB", TOP_W - 20);
            lower();
            for (int i = 0; i < n; i++) {
                int y = Y + i * H - scroll;
                if (y + H <= Y || y >= SCREEN_H) continue;
                bool on = i + 1 == at;
                if (on) box(0, y, LOW_W, H, t.pick); else box(0, y + H - 1, LOW_W, 1, t.line);
                start_words(files[i].name, 14, y + H / 2, 15, on ? 0xFFFFFF : t.ink, on, 206, LOW_W);
                if (on) {
                    int w = label_width(_("Import"), 13, true) + 20, x = from_start(LOW_W - 10 - w, w, LOW_W);
                    rounded(x, y + 6, w, 26, 0xFFFFFF);
                    words(_("Import"), x + w / 2, y + 19, 13, 0x1F4FA8, true, TEXT_CENTER, 0);
                } else { size_text(b, sizeof b, files[i].size); end_words(b, 12, y + H / 2, 13, t.faint, false, 0, LOW_W); }
                if (list_hit(y, H, Y, ROOM)) { if (on) picked = at; else at = i + 1; awake = 3; }
            }
            if (!n) wrapped(_("No decks here yet. Copy .apkg files from Anki to the folder 3ds/kioku/decks."), 14, Y + 6, LOW_W - 28, 14, t.ink, align);
            list_bar(scroll, n, H, Y, ROOM);
            box(0, 0, LOW_W, Y, t.paper);
            uint32_t c = at ? t.panel : t.pick, ink = at ? t.ink : 0xFFFFFF;
            rounded(6, 46, LOW_W - 12, 52, pressed(6, 46, LOW_W - 12, 52) ? shade(c) : c);
            icon(ICON_WIFI, from_start(32, 0, LOW_W), 72, at ? t.accent : 0xFFFFFF);
            start_words(_("Receive over Wi-Fi"), 56, 62, 15, ink, true, 220, LOW_W);
            start_words(_("From a phone or computer"), 56, 82, 13, at ? t.faint : 0xFFFFFF, false, 220, LOW_W);
            icon(turned() ? ICON_LEFT : ICON_RIGHT, from_start(LOW_W - 24, 0, LOW_W), 72, at ? t.faint : 0xFFFFFF);
            start_words(_("On the SD card"), 14, 112, 13, t.faint, true, 0, LOW_W);
            if (hit(6, 46, LOW_W - 12, 52)) picked = 0;
            if (header(_("Choose a file"))) picked = -1;
            end();
        }
    }
    tapped = false;
    if (picked == 0) {
        char path[400];
        if (wifi_screen(path, sizeof path)) import_run(path);
    } else if (picked > 0) import_run(files[picked - 1].path);
    for (int i = 0; i < n; i++) free(files[i].path);
    free(files);
    awake = 3;
}

// ---- adding cards ----
static int64_t pick_deck(int64_t selected)
{
    Deck *d;
    int n = decks_load(&d, now()), at = 0;
    const char **names = malloc((n + 1) * sizeof *names);
    int64_t id = 0;
    if (names) {
        names[0] = _("+ New deck");
        for (int i = 0; i < n; i++) { names[i + 1] = d[i].name; if (d[i].id == selected) at = i + 1; }
        at = choose(_("Add to which deck?"), names, n + 1, at);
        if (at > 0) id = d[at - 1].id;
        else if (at == 0) {
            char name[300] = "";
            if (type_text(_("Name of the new deck (A::B puts B inside A)"), name, sizeof name) && *name) id = deck_make(name);
        }
    }
    free(names);
    decks_free(d, n);
    return id;
}
static void add_screen(int64_t selected)
{
    int64_t deck = pick_deck(selected);
    static char front[1500], back[1500];
    int added = 0;
    while (deck && !leaving) {
        *front = *back = 0;
        if (!type_text(_("Question"), front, sizeof front) || !*front) break;
        if (!type_text(_("Answer"), back, sizeof back)) break;
        static const char *const WAYS[] = {"Question to answer", "Both ways (two cards)", "Throw it away"};
        int way = pick(front, WAYS, 3);
        if (way == 0 || way == 1) {
            Str q = {0}, a = {0};
            to_html(front, &q); to_html(back, &a);
            if (note_add(deck, q.p, a.p, way == 1)) added++; else message(_("Not saved"), store_error());
            str_free(&q); str_free(&a);
        }
        static const char *const MORE[] = {"Add another card", "Finished"};
        char title[60];
        snprintf(title, sizeof title, _("Notes added: %d"), added);
        if (pick(title, MORE, 2) != 0) break;
    }
}

// ---- statistics ----
static void stats_screen(void)
{
    Stats s;
    stats_load(&s, now());
    awake = 3;
    while (tick()) {
        bool back = down & (KEY_B | KEY_START | KEY_A);
        if (begin()) {
            char b[80];
            start_words(_("Last 12 weeks"), 20, 22, 17, t.ink, true, 0, TOP_W);
            int most = 1, weekday = (int)((day_of(now()) + 3) % 7); // day 0 was a Thursday
            for (int i = 0; i < 84; i++) if (s.past[i] > most) most = s.past[i];
            for (int i = 0; i < 84; i++) {
                int column = 11 - (i + 6 - weekday) / 7, row = ((weekday - i) % 7 + 7) % 7;
                if (column < 0) continue;
                int x = from_start(20 + column * 19, 16, TOP_W), y = 42 + row * 19;
                panel(x, y, 16, 16, t.line);
                if (s.past[i]) panel_over(x, y, 16, 16, t.good_ink, 90 + 165 * s.past[i] / most);
            }
            int x = from_start(262, 122, TOP_W);
            rounded(x, 42, 122, 130, t.pick);
            snprintf(b, sizeof b, "%d", s.streak);
            words(b, x + 61, 92, 52, 0xFFFFFF, true, TEXT_CENTER, 110);
            words(s.streak == 1 ? _("day in a row") : _("days in a row"), x + 61, 138, 14, 0xFFFFFF, true, TEXT_CENTER, 112);
            snprintf(b, sizeof b, _("Today: %d answers, %d min"), s.today, s.minutes);
            start_words(b, 20, 210, 14, t.ink, true, 220, TOP_W);
            if (s.answered) { snprintf(b, sizeof b, _("Remembered: %d%%"), (s.right * 100 + s.answered / 2) / s.answered); end_words(b, 16, 210, 14, t.ink, true, 130, TOP_W); }
            lower();
            int parts[] = {s.mature, s.young, s.fresh}, at = 12;
            uint32_t colors[] = {t.good_ink, t.again_ink, t.accent};
            static const char *const NAMES[] = {"Known", "Learning", "New"};
            for (int i = 0; i < 3 && s.total; i++) { int w = (int)((int64_t)parts[i] * 296 / s.total); if (w) box(from_start(at, w, LOW_W), 50, w > 3 ? w - 2 : w, 14, colors[i]); at += w; }
            at = 12;
            for (int i = 0; i < 3; i++) {
                snprintf(b, sizeof b, "%s %d", _(NAMES[i]), parts[i]);
                panel(from_start(at, 10, LOW_W), 73, 10, 10, colors[i]);
                start_words(b, at + 15, 78, 13, t.ink, false, 88, LOW_W);
                at += 102;
            }
            start_words(_("Reviews in the next 14 days"), 12, 105, 14, t.ink, true, 290, LOW_W);
            most = 1;
            for (int i = 0; i < 14; i++) if (s.next[i] > most) most = s.next[i];
            for (int i = 0; i < 14; i++) {
                int h = 66 * s.next[i] / most, left = from_start(12 + i * 21, 19, LOW_W);
                if (s.next[i] && h < 2) h = 2;
                box(left, 206 - h, 19, h, i ? settings.dark ? t.pick : t.back2 : t.accent);
                snprintf(b, sizeof b, "%d", s.next[i]);
                if (s.next[i]) words(b, left + 9, 199 - h, 10, t.ink, false, TEXT_CENTER, 21);
            }
            box(12, 206, 292, 1, t.faint);
            start_words(_("today"), 12, 220, 12, t.faint, false, 0, LOW_W);
            end_words(_("in 2 weeks"), 14, 220, 12, t.faint, false, 0, LOW_W);
            if (header(_("Statistics"))) back = true;
            snprintf(b, sizeof b, _("Cards: %d"), s.total);
            end_words(b, 12, 20, 13, t.faint, false, 110, LOW_W);
            end();
        }
        if (back) break;
    }
    awake = 3;
}

// ---- settings ----
static const char *const LANGUAGE_NAMES[] = {"English", "Français", "العربية"};
static void settings_screen(void)
{
    static const char *const NAMES[] = {"New cards each day", "Reviews each day", "Remember goal", "Text size", "Colours", "Play sounds", "Language"};
    static const char *const ABOUT[] = {"More new cards now, more reviews later.", "The most reviews a deck shows in one day.",
        "Higher: you forget less, and review more.", "The size of the text on the cards.", "Dark is easier on the eyes at night.", "Play a card's sounds when it appears.", "The language of the menus. Cards stay as they are."};
    static const char *const TEXT[] = {"Small", "Normal", "Large", "Huge"};
    const int H = 40, Y = 40, ROOM = 200, ROWS = 7;
    int at = 0, scroll = 0;
    awake = 3;
    while (tick()) {
        int change = 0;
        bool back = down & (KEY_B | KEY_START);
        if (down & (KEY_DOWN | KEY_UP)) { at = (at + (down & KEY_DOWN ? 1 : ROWS - 1)) % ROWS; scroll = list_show(scroll, at, H, ROOM); }
        scroll = list_drag(scroll, ROWS, H, Y, ROOM);
        u32 again = hidKeysDownRepeat();
        if (again & KEY_LEFT) change = -1;
        if (again & (KEY_RIGHT | KEY_A)) change = 1;
        if (begin()) {
            int px = SIZES[settings.text_size]; // a card as it will look
            study_card(0, 0);
            words("Kioku", TOP_W / 2, 84 - px / 2, px, t.faint, false, TEXT_CENTER, 0);
            box(40, 94, TOP_W - 80, 1, t.line);
            words(_("memory"), TOP_W / 2, 108 + px / 2, px, t.ink, true, TEXT_CENTER, 0);
            words(_(ABOUT[at]), TOP_W / 2, 172, 14, t.faint, false, TEXT_CENTER, CARD_W);
            if (!audio_ready()) words(_("No sound: dump the DSP firmware with Luma3DS or DSP1."), TOP_W / 2, 204, 12, t.again_ink, false, TEXT_CENTER, CARD_W);
            lower();
            for (int i = 0; i < ROWS; i++) {
                int y = Y + i * H - scroll;
                if (y + H <= Y || y >= SCREEN_H) continue;
                char v[24];
                box(0, y, LOW_W, H, t.panel);
                box(0, y + H - 1, LOW_W, 1, t.line);
                if (i == at) box(from_start(0, 4, LOW_W), y, 4, H - 1, t.accent);
                start_words(_(NAMES[i]), 14, y + H / 2, 14, t.ink, i == at, 156, LOW_W);
                if (i == 0) snprintf(v, sizeof v, "%d", settings.new_per_day);
                if (i == 1) snprintf(v, sizeof v, "%d", settings.reviews_per_day);
                if (i == 2) snprintf(v, sizeof v, "%d%%", settings.retention);
                if (i == 3) snprintf(v, sizeof v, "%s", _(TEXT[settings.text_size]));
                if (i == 4) snprintf(v, sizeof v, "%s", settings.dark ? _("Dark") : _("Light"));
                if (i == 5) snprintf(v, sizeof v, "%s", settings.autoplay ? _("Yes") : _("No"));
                if (i == 6) snprintf(v, sizeof v, "%s", LANGUAGE_NAMES[settings.language]);
                int x = from_start(178, 134, LOW_W);
                for (int k = 0; k < 2; k++) {
                    int left = x + k * 98;
                    bool on = pressed(left, y, 36, H) && start_y >= Y;
                    rounded(left, y + 5, 36, 29, on ? t.line : t.paper);
                    box(left + 12, y + 19, 12, 2, t.ink);
                    if (k) box(left + 17, y + 14, 2, 12, t.ink);
                    if (list_hit(y, H, Y, ROOM) && start_x >= left && start_x < left + 36) { at = i; change = k ? 1 : -1; }
                }
                words(v, x + 67, y + H / 2, 14, t.ink, true, TEXT_CENTER, 60);
                if (list_hit(y, H, Y, ROOM)) { at = i; awake = 3; }
            }
            list_bar(scroll, ROWS, H, Y, ROOM);
            if (header(_("Settings"))) back = true;
            end();
        }
        if (change) {
#define CLAMP(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
            if (at == 0) settings.new_per_day = CLAMP(settings.new_per_day + change * 5, 0, 500);
            if (at == 1) settings.reviews_per_day = CLAMP(settings.reviews_per_day + change * 50, 0, 5000);
            if (at == 2) settings.retention = CLAMP(settings.retention + change, 75, 97);
            if (at == 3) settings.text_size = CLAMP(settings.text_size + change, 0, 3);
            if (at == 4) { settings.dark = !settings.dark; set_theme(); }
            if (at == 5) settings.autoplay = !settings.autoplay;
            if (at == 6) settings.language = (settings.language + change + LANGUAGES) % LANGUAGES;
        }
        if (back) break;
    }
    settings_save();
    awake = 3;
}

// ---- the list of decks ----
static void deck_menu(const Deck *d)
{
    static const char *const OPTIONS[] = {"Send progress to Anki", "Rename", "Bring back hidden cards", "Delete this deck"};
    char b[300];
    switch (pick(d->leaf, OPTIONS, 4)) {
    case 0: {
        static const char *const WHAT[] = {"This deck", "All my decks"};
        int what = pick(_("Send to Anki"), WHAT, 2);
        if (what == 0) export_run(d->id, d->leaf);
        if (what == 1) export_run(0, "All decks");
        break;
    }
    case 1:
        snprintf(b, sizeof b, "%s", d->name);
        if (type_text(_("Deck name"), b, sizeof b) && !deck_rename(d->id, b)) message(_("Not renamed"), _("Another deck has this name already, or the name cannot be used."));
        break;
    case 2:
        snprintf(b, sizeof b, _("%d cards are back."), deck_unsuspend(d->id));
        message(_("Hidden cards"), b);
        break;
    case 3:
        if (sure(_("Delete this deck, its cards and your progress?"))) deck_delete(d->id);
    }
}

static void home_screen(void)
{
    Deck *d = NULL;
    int n = 0, at = 0, scroll = 0;
    int64_t selected = 0, day = 0;
    bool stale = true;
    Stats s = {0};
    const int H = 38, ROOM = 190;
    while (tick()) {
        if (stale || day_of(now()) != day) {
            decks_free(d, n);
            day = day_of(now());
            n = decks_load(&d, now());
            stats_load(&s, now());
            at = 0;
            for (int i = 0; i < n; i++) if (d[i].id == selected) at = i;
            stale = false;
            awake = 3;
        }
        // The rows that can be seen: not those inside a closed deck.
        int rows[n + 1], count = 0, place = 0;
        for (int i = 0, closed = 99; i < n; i++) {
            if (d[i].depth > closed) continue;
            closed = d[i].folded ? d[i].depth : 99;
            if (i <= at) place = count;
            rows[count++] = i;
        }
        if (count) at = rows[place];
        enum { NOTHING, OPEN, FOLD, MENU, IMPORT, ADD, STATS, SETTINGS, QUIT } act = NOTHING;
        u32 again = hidKeysDownRepeat();
        int step = (again & KEY_DOWN ? 1 : 0) - (again & KEY_UP ? 1 : 0);
        if (count) {
            if (step) {
                place = (place + step + count) % count;
                scroll = list_show(scroll, place, H, ROOM);
            }
            at = rows[place];
            if (down & KEY_A) act = OPEN;
            if (down & KEY_X) act = MENU;
            if ((down & KEY_LEFT && d[at].parent && !d[at].folded) || (down & KEY_RIGHT && d[at].folded)) act = FOLD;
        }
        scroll = list_drag(scroll, count, H, 0, ROOM);
        if (down & KEY_Y) act = ADD;
        if (down & KEY_R) act = IMPORT;
        if (down & KEY_SELECT) act = SETTINGS;
        if (down & KEY_L) act = STATS;
        if (down & KEY_START) act = QUIT;
        if (count) selected = d[at].id;
        if (begin()) {
            char b[100];
            time_t clock = now();
            struct tm *w = gmtime(&clock);
            ground("Kioku");
            strftime(b, sizeof b, settings.language == IN_ENGLISH ? "%a %d %b  %H:%M" : "%d/%m/%Y  %H:%M", w);
            end_words(b, 20, 22, 13, t.soft, false, 0, TOP_W);
            stack(20, 56, TOP_W - 40, 132);
            if (count) {
                Deck *k = &d[at];
                snprintf(b, sizeof b, k->cards == 1 ? _("%d card") : _("%d cards"), k->cards);
                end_words(b, 38, 85, 13, t.faint, false, 0, TOP_W);
                start_words(k->leaf, 38, 84, 23, t.ink, true, 312 - label_width(b, 13, false), TOP_W);
                static const char *const NAMES[] = {"To review", "Learning", "New"};
                int v[] = {k->due, k->learning, k->fresh}, all = k->due + k->learning + k->fresh;
                uint32_t colors[] = {t.good_ink, t.again_ink, t.accent}, bars[] = {t.good, t.again, t.easy};
                box(38, 168, 324, 6, t.line);
                for (int i = 0, x = 0; i < 3; i++) {
                    snprintf(b, sizeof b, "%d", v[i]);
                    start_words(b, 38 + i * 112, 124, 34, v[i] ? colors[i] : t.faint, true, 104, TOP_W);
                    start_words(_(NAMES[i]), 38 + i * 112, 153, 13, t.faint, false, 104, TOP_W);
                    int end = all ? (v[0] + (i > 0 ? v[1] : 0) + (i > 1 ? v[2] : 0)) * 324 / all : 0;
                    if (end > x) box(from_start(38 + x, end - x, TOP_W), 168, end - x, 6, bars[i]);
                    x = end;
                }
            } else {
                words(_("No decks yet"), TOP_W / 2, 104, 24, t.ink, true, TEXT_CENTER, 330);
                words(_("Import an Anki deck, or add your own cards."), TOP_W / 2, 138, 14, t.faint, false, TEXT_CENTER, 330);
            }
            int edge = TOP_W - 20;
            if (s.streak) {
                snprintf(b, sizeof b, s.streak == 1 ? _("%d day in a row") : _("%d days in a row"), s.streak);
                end_words(b, 20, 220, 13, t.on_ground, true, 130, TOP_W);
                edge -= label_width(b, 13, true) + 12;
            }
            const char *const HINTS[] = {_("Study"), _("Deck menu"), _("Add")};
            if (count) hints(HINTS, "AXY", edge); else hints(HINTS + 2, "Y", edge);
            lower();
            for (int i = 0; i < count; i++) {
                int y = i * H - scroll;
                if (y > ROOM || y + H < 0) continue;
                Deck *k = &d[rows[i]];
                int x = 30 + (k->depth < 6 ? k->depth : 6) * 16, waiting = k->fresh + k->learning + k->due, end = 10;
                bool on = i == place;
                uint32_t ink = on ? 0xFFFFFF : waiting ? t.ink : t.faint;
                if (on) box(0, y, LOW_W, H, t.pick); else box(0, y + H - 1, LOW_W, 1, t.line);
                if (k->parent) icon(!k->folded ? ICON_DOWN : turned() ? ICON_SMALL_LEFT : ICON_SMALL_RIGHT, from_start(x - 12, 0, LOW_W), y + H / 2, on ? 0xFFFFFF : t.faint);
                if (on && waiting) {
                    int w = label_width(_("Study"), 13, true) + 20, left = from_start(LOW_W - 10 - w, w, LOW_W);
                    rounded(left, y + 6, w, 26, 0xFFFFFF);
                    words(_("Study"), left + w / 2, y + 19, 13, 0x1F4FA8, true, TEXT_CENTER, 0);
                    end += w + 10;
                }
                if (waiting) { snprintf(b, sizeof b, "%d", waiting); end_words(b, end, y + H / 2, 15, ink, true, 0, LOW_W); end += label_width(b, 15, true); }
                else { icon(ICON_TICK, from_start(LOW_W - 20, 0, LOW_W), y + H / 2, on ? 0xFFFFFF : t.good_ink); end += 20; }
                start_words(k->leaf, x, y + H / 2, 15, ink, on || k->parent, LOW_W - x - end - 10, LOW_W);
                if (list_hit(y, H, 0, ROOM)) { // the first touch chooses a deck, the next one opens it
                    at = rows[i]; selected = k->id; awake = 3;
                    int side = turned() ? LOW_W - start_x : start_x;
                    act = k->parent && side < x ? FOLD : on ? OPEN : NOTHING;
                }
            }
            list_bar(scroll, count, H, 0, ROOM);
            box(0, ROOM, LOW_W, SCREEN_H - ROOM, t.panel);
            box(0, ROOM, LOW_W, 1, t.line);
            static const char *const BAR[] = {"Import", "Add", "Stats", "Settings"};
            for (int i = 0; i < 4; i++) {
                int x = from_start(i * 80, 80, LOW_W);
                if (pressed(x, ROOM + 1, 80, 49)) box(x, ROOM + 1, 80, 49, t.line);
                icon(ICON_IMPORT + i, x + 40, ROOM + 16, t.accent);
                words(_(BAR[i]), x + 40, ROOM + 36, 12, t.ink, true, TEXT_CENTER, 76);
                if (hit(x, ROOM + 1, 80, 49)) act = IMPORT + i;
            }
            end();
        }
        if (act == QUIT) break;
        if (act == NOTHING) continue;
        stale = true;
        if (act == OPEN) { char name[300]; snprintf(name, sizeof name, "%s", d[at].leaf); study_screen(d[at].id, name); }
        if (act == FOLD) deck_fold(d[at].id, !d[at].folded);
        if (act == MENU) deck_menu(&d[at]);
        if (act == IMPORT) import_screen();
        if (act == ADD) add_screen(selected);
        if (act == STATS) stats_screen();
        if (act == SETTINGS) settings_screen();
        // The touch that brought us back must not press something here.
        tapped = false;
    }
    decks_free(d, n);
}

static void hook(APT_HookType type, void *unused) { (void)unused; if (type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP) awake = 3; }

static void refuse(const char *why) // when even text cannot be drawn
{
    consoleInit(GFX_BOTTOM, NULL);
    printf("\nKioku could not start:\n\n%s\n\nPress START.", why);
    while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
}

static const char *const WELCOME[] = {"romfs:/Welcome.txt", "romfs:/Bienvenue.txt", "romfs:/Marhaba.txt"};
static void first_language(void) // asked once; the console's own language is proposed
{
    u8 system = 0;
    if (R_SUCCEEDED(cfguInit())) { CFGU_GetSystemLanguage(&system); cfguExit(); }
    int at = choose("Language / Langue / اللغة", LANGUAGE_NAMES, LANGUAGES, system == CFG_LANGUAGE_FR ? IN_FRENCH : IN_ENGLISH);
    settings.language = at < 0 ? IN_ENGLISH : at;
    settings_save();
}

int main(void)
{
    gfxInitDefault();
    hidSetRepeatParameters(20, 4);
    romfsInit();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(8192);
    C2D_Prepare();
    top_target = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    low_target = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    static aptHookCookie cookie;
    aptHook(&cookie, hook, NULL);
    mkdir("sdmc:/3ds", 0777);
    mkdir(FOLDER, 0777);
    mkdir(FOLDER "/decks", 0777);
    struct stat old;
    bool first = stat(FOLDER "/collection.db", &old) != 0;
    if (!icons_start() || !text_start()) refuse("The fonts could not be read.");
    else if (!store_open(FOLDER "/collection.db")) refuse(store_error());
    else {
        set_theme();
        audio_start();
        if (first) { first_language(); ImportResult r; import_file(WELCOME[settings.language], FOLDER "/import.tmp", now(), &r, NULL); }
        home_screen();
        audio_stop();
        store_close();
    }
    aptUnhook(&cookie);
    text_stop();
    icons_stop();
    C2D_Fini();
    C3D_Fini();
    romfsExit();
    gfxExit();
    return 0;
}
