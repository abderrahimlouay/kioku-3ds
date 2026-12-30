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
    Run runs[9];
    char lines[700], *line = lines;
    Page page = {runs, 0, 9};
    snprintf(lines, sizeof lines, "%s", text);
    while (line && page.count < 9) { // each line has a direction of its own
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (page.count) runs[page.count++] = (Run){.kind = RUN_BREAK, .align = ALIGN_CENTER, .size = 1, .color = NO_COLOR, .text = ""};
        runs[page.count++] = (Run){.kind = RUN_TEXT, .align = ALIGN_CENTER, .size = 1, .color = NO_COLOR, .text = line};
        line = next;
    }
    Layout l = layout_make(&page, TOP_W - 40, 16, 10);
    awake = 3;
    while (tick()) {
        bool done = down & (KEY_A | KEY_B | KEY_START);
        if (begin()) {
            label(title, TOP_W / 2, 50, 20, t.ink, true, TEXT_CENTER, TOP_W - 20);
            layout_draw(&l, 20, 88, 0, SCREEN_H, t.ink, settings.dark);
            lower();
            done |= button(60, 90, 200, 56, "OK (A)", NULL, t.accent, 0xFFFFFF);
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
    const int H = 34, Y = 36, ROWS = 5;
    awake = 3;
    while (picked == -2 && tick()) {
        if (down & KEY_DOWN) at = (at + 1) % count;
        if (down & KEY_UP) at = (at + count - 1) % count;
        if (down & KEY_A) picked = at;
        if (down & KEY_B) picked = -1;
        if (at < scroll) scroll = at;
        if (at >= scroll + ROWS) scroll = at - ROWS + 1;
        if (begin()) {
            label(title, TOP_W / 2, 100, 20, t.ink, true, TEXT_CENTER, TOP_W - 20);
            lower();
            bool right = settings.language == IN_ARABIC; // the page is turned around
            label(title, right ? LOW_W - 12 : 12, 9, 14, t.faint, true, right ? TEXT_RIGHT : TEXT_LEFT, 200);
            if (quiet_button(right ? 8 : LOW_W - 78, 5, 70, 26, _("Back (B)"))) picked = -1;
            for (int i = scroll; i < count && i < scroll + ROWS; i++) {
                int y = Y + (i - scroll) * (H + 4);
                bool on = i == at;
                panel(8, y, LOW_W - 16, H, on ? t.accent : t.panel);
                label(options[i], right ? LOW_W - 20 : 20, y + 7, 15, on ? 0xFFFFFF : t.ink, false, right ? TEXT_RIGHT : TEXT_LEFT, LOW_W - 40);
                if (hit(8, y, LOW_W - 16, H)) picked = i;
            }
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
typedef struct { Card card, next[4]; CardText text; Layout layout; bool shown, open; int scroll; int64_t since; char *sounds[8]; int sound_count; char wait[4][16]; } Face;

static void face_side(Face *f, bool answer)
{
    Page page;
    if (f->layout.mark_count) settle();
    layout_free(&f->layout);
    for (int i = 0; i < f->sound_count; i++) free(f->sounds[i]);
    f->sound_count = 0;
    html_parse(answer ? f->text.answer : f->text.question, f->text.css, &page);
    f->layout = layout_make(&page, TOP_W - 28, SIZES[settings.text_size], 190);
    for (int i = 0; i < page.count; i++) if (page.runs[i].kind == RUN_SOUND && f->sound_count < 8) f->sounds[f->sound_count++] = strdup(page.runs[i].text);
    page_free(&page);
    f->shown = answer;
    f->scroll = 0;
    int most = f->layout.height - (SCREEN_H - 20);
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

static void draw_face(const Face *f)
{
    int h = f->layout.height, room = SCREEN_H - 20, y = h < room ? (SCREEN_H - h) / 2 : 10 - f->scroll;
    layout_draw(&f->layout, 14, y, 0, SCREEN_H, t.ink, settings.dark);
    if (h > room) {
        int bar = SCREEN_H * room / h;
        if (bar < 16) bar = 16;
        box(TOP_W - 5, 0, 3, SCREEN_H, t.line);
        box(TOP_W - 5, (SCREEN_H - bar) * f->scroll / (h - room), 3, bar, t.faint);
    }
}

static void counts(int x, int y, int px, int fresh, int learning, int due)
{
    char b[16];
    int numbers[] = {due, learning, fresh};
    uint32_t colors[] = {t.good, t.again, t.accent};
    for (int i = 0; i < 3; i++) {
        snprintf(b, sizeof b, "%d", numbers[i]);
        label(b, x, y, px, numbers[i] ? colors[i] : t.line, true, TEXT_RIGHT, 0);
        x -= px * 11 / 5;
    }
}

static void study_screen(int64_t deck, const char *name)
{
    Study s = {0};
    Face f = {0};
    Card c;
    int fresh = 0, learning = 0, due = 0;
    study_begin(&s, deck, now());
    bool any = study_next(&s, now(), &c) && face_open(&f, &c);
    study_counts(&s, now(), &fresh, &learning, &due);
    awake = 3;
    while (tick()) {
        enum { NOTHING, SHOW, ANSWER, UNDO, MENU, PLAY, LEAVE } act = NOTHING;
        int rating = 0;
        if (down & KEY_START) act = LEAVE;
        if (down & KEY_L) act = UNDO;
        if (any) {
            int most = f.layout.height - (SCREEN_H - 20), before = f.scroll;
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
            if (any) draw_face(&f);
            else {
                label(_("Done for now"), TOP_W / 2, 70, 28, t.ink, true, TEXT_CENTER, 0);
                label(name, TOP_W / 2, 116, 16, t.faint, false, TEXT_CENTER, TOP_W - 40);
                label(learning ? _("Some cards come back later today.") : _("Come back tomorrow for the next cards."), TOP_W / 2, 146, 16, t.faint, false, TEXT_CENTER, TOP_W - 20);
            }
            lower();
            if (quiet_button(6, 6, 50, 28, _("Decks"))) act = LEAVE;
            if (button(59, 6, 48, 28, _("Undo"), NULL, t.line, s.undo ? t.ink : t.faint)) act = UNDO;
            if (any) {
                if (quiet_button(110, 6, 46, 28, _("More"))) act = MENU;
                if (f.sound_count && quiet_button(159, 6, 42, 28, _("Play"))) act = PLAY;
                counts(LOW_W - 12, 9, 16, fresh, learning, due);
                if (!f.shown) { if (button(6, 40, LOW_W - 12, SCREEN_H - 46, _("Show answer"), _("any of A B X Y"), t.panel, t.ink)) act = SHOW; }
                else {
                    static const char *const NAMES[] = {"Again  B", "Hard  Y", "Good  A", "Easy  X"};
                    const uint32_t colors[] = {t.again, t.hard, t.good, t.easy};
                    for (int i = 0; i < 4; i++)
                        if (button(6 + i % 2 * 156, 40 + i / 2 * 99, 152, 95, _(NAMES[i]), f.wait[i], colors[i], 0xFFFFFF)) { act = ANSWER; rating = i + 1; }
                }
            } else if (button(60, 100, 200, 56, _("Back to decks (A)"), NULL, t.accent, 0xFFFFFF)) act = LEAVE;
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
            next = true;
        }
        if (act == UNDO && s.undo) {
            int64_t id = study_undo(&s);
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
static struct { const char *path; int64_t deck; bool export; ImportResult result; ExportResult written; volatile bool done; bool ok; char stage[40]; volatile int at, total; } job;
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
        int at = job.at, total = job.total;
        label(job.export ? _("Exporting") : _("Importing"), TOP_W / 2, 70, 24, t.ink, true, TEXT_CENTER, 0);
        label(_(job.stage), TOP_W / 2, 112, 16, t.faint, false, TEXT_CENTER, 0);
        panel(60, 146, 280, 12, t.line);
        if (total > 0 && at > 0) panel(60, 146, 4 + (int)(276LL * (at < total ? at : total) / total), 12, t.accent);
        lower();
        label(_("Please keep the console on."), LOW_W / 2, 108, 15, t.faint, false, TEXT_CENTER, 0);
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
    job.path = path; job.deck = deck; job.export = true;
    job_run();
    if (job.ok) {
        int at = snprintf(b, sizeof b, _("%d cards and %d answers are in this file on the SD card:"), job.written.cards, job.written.answers);
        snprintf(b + at, sizeof b - at, "\n3ds/kioku/to-anki/\n%s.apkg\n%s", clean, _("On the computer, open it with the Kioku add-on for Anki."));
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
                label(_("Decks over Wi-Fi"), TOP_W / 2, 20, 22, t.ink, true, TEXT_CENTER, TOP_W - 20);
                label(_("On a computer or phone on the same Wi-Fi,"), TOP_W / 2, 66, 15, t.faint, false, TEXT_CENTER, TOP_W - 16);
                label(_("open this address in the browser:"), TOP_W / 2, 88, 15, t.faint, false, TEXT_CENTER, TOP_W - 16);
                label(address, TOP_W / 2, 118, 20, t.accent, true, TEXT_CENTER, TOP_W - 8);
                if (w.receiving) {
                    label(w.name, TOP_W / 2, 164, 15, t.ink, false, TEXT_CENTER, TOP_W - 40);
                    panel(60, 196, 280, 12, t.line);
                    if (w.at) panel(60, 196, 4 + (int)(276 * w.at / w.total), 12, t.accent);
                } else if (w.files) {
                    label(_("Received:"), TOP_W / 2, 160, 15, t.good, true, TEXT_CENTER, 0);
                    label(w.name, TOP_W / 2, 184, 15, t.ink, false, TEXT_CENTER, TOP_W - 40);
                }
                lower();
                if (ready && button(40, 60, 240, 60, _("Import it now (A)"), NULL, t.accent, 0xFFFFFF)) wanted = true;
                if (button(40, ready ? 134 : 90, 240, 60, _("Back (B)"), NULL, t.line, t.ink)) back = true;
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
static void import_screen(void)
{
    Found *files;
    int n = find_files(&files);
    const char **names = malloc((n + 2) * sizeof *names);
    if (names) {
        names[0] = _("+ Receive over Wi-Fi");
        for (int i = 0; i < n; i++) names[i + 1] = files[i].name;
        if (!n) names[1] = _("+ From the SD card");
        int at = choose(_("Import a deck"), names, n ? n + 1 : 2, n ? 1 : 0);
        if (at == 0) {
            char path[400];
            if (wifi_screen(path, sizeof path)) import_run(path);
        } else if (at > 0 && n) import_run(files[at - 1].path);
        else if (at > 0) {
            char b[400];
            snprintf(b, sizeof b, "%s\n3ds/kioku/decks", _("Copy .apkg files from Anki (or .txt files with a tab between question and answer) to this folder on the SD card:"));
            message(_("No decks found"), b);
        }
    }
    free(names);
    for (int i = 0; i < n; i++) free(files[i].path);
    free(files);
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
            label(_("Last 12 weeks"), 16, 10, 16, t.ink, true, TEXT_LEFT, 0);
            int most = 1, weekday = (int)((day_of(now()) + 3) % 7); // day 0 was a Thursday
            for (int i = 0; i < 84; i++) if (s.past[i] > most) most = s.past[i];
            for (int i = 0; i < 84; i++) {
                int column = 11 - (i + 6 - weekday) / 7, row = ((weekday - i) % 7 + 7) % 7;
                if (column < 0) continue;
                panel(16 + column * 18, 38 + row * 18, 15, 15, t.line);
                if (s.past[i]) C2D_DrawRectSolid(16 + column * 18, 38 + row * 18, 0, 15, 15, rgba(t.good, 70 + 185 * s.past[i] / most));
            }
            snprintf(b, sizeof b, "%d", s.streak);
            label(b, 316, 34, 40, t.ink, true, TEXT_CENTER, 0);
            label(s.streak == 1 ? _("day in a row") : _("days in a row"), 316, 88, 14, t.faint, false, TEXT_CENTER, 0);
            snprintf(b, sizeof b, _("Today: %d answers, %d min"), s.today, s.minutes);
            label(b, 16, 178, 16, t.ink, false, TEXT_LEFT, 370);
            if (s.answered) snprintf(b, sizeof b, _("Remembered in the last 30 days: %d%%"), (s.right * 100 + s.answered / 2) / s.answered);
            else snprintf(b, sizeof b, "%s", _("Remembered: known after your first reviews"));
            label(b, 16, 204, 16, t.ink, false, TEXT_LEFT, 370);
            lower();
            snprintf(b, sizeof b, _("Cards: %d"), s.total);
            label(b, 12, 9, 15, t.ink, true, TEXT_LEFT, 0);
            if (quiet_button(LOW_W - 78, 5, 70, 26, _("Back (B)"))) back = true;
            int parts[] = {s.mature, s.young, s.fresh}, x = 12;
            uint32_t colors[] = {t.good, t.hard, t.accent};
            static const char *const NAMES[] = {"Known well", "Learning", "New"};
            for (int i = 0; i < 3 && s.total; i++) { int w = (int)((int64_t)parts[i] * 296 / s.total); if (w) box(x, 40, w, 14, colors[i]); x += w; }
            for (int i = 0; i < 3; i++) { snprintf(b, sizeof b, "%s %d", _(NAMES[i]), parts[i]); box(12 + i * 104, 64, 8, 8, colors[i]); label(b, 24 + i * 104, 60, 12, t.ink, false, TEXT_LEFT, 90); }
            label(_("Reviews in the next 14 days"), 12, 88, 14, t.ink, true, TEXT_LEFT, 0);
            most = 1;
            for (int i = 0; i < 14; i++) if (s.next[i] > most) most = s.next[i];
            for (int i = 0; i < 14; i++) {
                int h = 80 * s.next[i] / most;
                if (s.next[i] && h < 2) h = 2;
                box(12 + i * 21, 212, 18, 1, t.line);
                box(12 + i * 21, 212 - h, 18, h, t.accent);
                snprintf(b, sizeof b, "%d", s.next[i]);
                if (s.next[i]) label(b, 21 + i * 21, 196 - h, 10, t.faint, false, TEXT_CENTER, 0);
                if (i % 7 == 0 || i == 13) label(i == 0 ? _("today") : i == 7 ? "+7" : "+13", i ? 21 + i * 21 : 12, 215, 11, t.faint, false, i ? TEXT_CENTER : TEXT_LEFT, 0);
            }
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
    int at = 0;
    awake = 3;
    while (tick()) {
        int change = 0;
        bool back = down & (KEY_B | KEY_START);
        if (down & KEY_DOWN) at = (at + 1) % 7;
        if (down & KEY_UP) at = (at + 6) % 7;
        u32 again = hidKeysDownRepeat();
        if (again & KEY_LEFT) change = -1;
        if (again & (KEY_RIGHT | KEY_A)) change = 1;
        if (begin()) {
            label(_("Settings"), TOP_W / 2, 60, 24, t.ink, true, TEXT_CENTER, 0);
            label(_(ABOUT[at]), TOP_W / 2, 104, 15, t.faint, false, TEXT_CENTER, TOP_W - 16);
            label(audio_ready() ? "" : _("No sound: dump the DSP firmware with Luma3DS or DSP1."), TOP_W / 2, 200, 12, t.faint, false, TEXT_CENTER, TOP_W - 16);
            lower();
            bool right = settings.language == IN_ARABIC;
            int x = right ? 16 : 186;
            if (quiet_button(right ? 8 : LOW_W - 78, 4, 70, 26, _("Back (B)"))) back = true;
            for (int i = 0; i < 7; i++) {
                int y = 34 + i * 29;
                char v[24];
                panel(8, y, LOW_W - 16, 27, t.panel);
                if (i == at) box(right ? LOW_W - 12 : 8, y + 2, 4, 23, t.accent);
                label(_(NAMES[i]), right ? LOW_W - 20 : 20, y + 4, 14, t.ink, i == at, right ? TEXT_RIGHT : TEXT_LEFT, 170);
                if (i == 0) snprintf(v, sizeof v, "%d", settings.new_per_day);
                if (i == 1) snprintf(v, sizeof v, "%d", settings.reviews_per_day);
                if (i == 2) snprintf(v, sizeof v, "%d%%", settings.retention);
                if (i == 3) snprintf(v, sizeof v, "%s", _(TEXT[settings.text_size]));
                if (i == 4) snprintf(v, sizeof v, "%s", settings.dark ? _("Dark") : _("Light"));
                if (i == 5) snprintf(v, sizeof v, "%s", settings.autoplay ? _("Yes") : _("No"));
                if (i == 6) snprintf(v, sizeof v, "%s", LANGUAGE_NAMES[settings.language]);
                label(v, x + 59, y + 4, 14, t.ink, true, TEXT_CENTER, 62);
                if (button(x, y + 2, 28, 23, "-", NULL, t.line, t.ink)) { at = i; change = -1; }
                if (button(x + 90, y + 2, 28, 23, "+", NULL, t.line, t.ink)) { at = i; change = 1; }
            }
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
    const int H = 36, ROOM = 192;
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
                if (place * H < scroll) scroll = place * H;
                if ((place + 1) * H > scroll + ROOM) scroll = (place + 1) * H - ROOM;
            }
            at = rows[place];
            if (down & KEY_A) act = OPEN;
            if (down & KEY_X) act = MENU;
            if ((down & KEY_LEFT && d[at].parent && !d[at].folded) || (down & KEY_RIGHT && d[at].folded)) act = FOLD;
        }
        if (touching && dragged && start_y < ROOM) scroll += last_y - ty;
        if (scroll > count * H - ROOM) scroll = count * H - ROOM;
        if (scroll < 0) scroll = 0;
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
            label("Kioku", 16, 8, 20, t.accent, true, TEXT_LEFT, 0);
            strftime(b, sizeof b, settings.language == IN_ENGLISH ? "%a %d %b  %H:%M" : "%d/%m/%Y  %H:%M", w);
            label(b, TOP_W - 16, 12, 14, t.faint, false, TEXT_RIGHT, 0);
            if (count) {
                Deck *k = &d[at];
                label(k->leaf, 16, 52, 26, t.ink, true, TEXT_LEFT, TOP_W - 32);
                static const char *const NAMES[] = {"New", "Learning", "To review"};
                int v[] = {k->fresh, k->learning, k->due};
                uint32_t colors[] = {t.accent, t.again, t.good};
                for (int i = 0; i < 3; i++) {
                    snprintf(b, sizeof b, "%d", v[i]);
                    label(b, 16 + i * 126, 98, 36, v[i] ? colors[i] : t.faint, true, TEXT_LEFT, 0);
                    label(_(NAMES[i]), 16 + i * 126, 148, 14, t.faint, false, TEXT_LEFT, 0);
                }
                snprintf(b, sizeof b, k->cards == 1 ? _("%d card in this deck") : _("%d cards in this deck"), k->cards);
                label(b, 16, 178, 14, t.faint, false, TEXT_LEFT, 0);
                label(_("A study    X deck menu    Y add    START quit"), 16, 214, 12, t.faint, false, TEXT_LEFT, 0);
            } else {
                label(_("No decks yet"), TOP_W / 2, 84, 24, t.ink, true, TEXT_CENTER, 0);
                label(_("Import an Anki deck, or add your own cards."), TOP_W / 2, 124, 15, t.faint, false, TEXT_CENTER, 0);
            }
            if (s.today) snprintf(b, sizeof b, _("%d done today, %d in a row"), s.today, s.streak);
            else snprintf(b, sizeof b, _("%d in a row"), s.streak);
            if (s.streak) label(b, TOP_W - 16, 178, 14, t.faint, false, TEXT_RIGHT, 0);
            lower();
            for (int i = 0; i < count; i++) {
                int y = i * H - scroll;
                if (y > ROOM || y + H < 0) continue;
                Deck *k = &d[rows[i]];
                int x = 10 + (k->depth < 6 ? k->depth : 6) * 14;
                if (i == place) { box(0, y, LOW_W, H, t.panel); box(0, y, 4, H, t.accent); }
                box(0, y + H - 1, LOW_W, 1, t.line);
                bool ended = !k->fresh && !k->learning && !k->due;
                if (k->parent) label(k->folded ? "\xE2\x96\xB8" : "\xE2\x96\xBE", x, y + 8, 14, t.faint, false, TEXT_LEFT, 0);
                label(k->leaf, x + 16, y + 7, 15, ended ? t.faint : t.ink, k->depth == 0, TEXT_LEFT, LOW_W - 122 - x - 16);
                counts(LOW_W - 10, y + 8, 14, k->fresh, k->learning, k->due);
                if (tapped && start_y < ROOM && inside(0, y, LOW_W, H, start_x, start_y)) { at = rows[i]; selected = k->id; act = k->parent && start_x < x + 14 ? FOLD : OPEN; }
            }
            box(0, ROOM, LOW_W, SCREEN_H - ROOM, t.paper);
            box(0, ROOM, LOW_W, 1, t.line);
            static const char *const BAR[] = {"Import", "Add", "Stats", "Settings"};
            for (int i = 0; i < 4; i++) if (button(5 + i * 78, ROOM + 7, 75, 35, _(BAR[i]), NULL, i ? t.line : t.accent, i ? t.ink : 0xFFFFFF)) act = IMPORT + i;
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
    if (!text_start()) refuse("The fonts could not be read.");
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
    C2D_Fini();
    C3D_Fini();
    romfsExit();
    gfxExit();
    return 0;
}
