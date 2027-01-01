// The part of the program that knows nothing about the 3DS: decks, scheduling, import, card text.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sqlite3.h"

// ---- growing text ----
typedef struct { char *p; size_t n, cap; } Str;
void str_add(Str *s, const char *text, size_t length);
void str_puts(Str *s, const char *text);
void str_putc(Str *s, char c);
void str_free(Str *s);
int utf8_get(const char *text, size_t length, uint32_t *code); // bytes used, at least 1
void str_utf8(Str *s, uint32_t code);

// ---- the words of the interface (words.c) ----
enum { IN_ENGLISH, IN_FRENCH, IN_ARABIC, LANGUAGES };
const char *_(const char *english); // in the language of the settings; texts that are not ours come back as they are

// ---- scheduling (FSRS-6) ----
enum { NEW, LEARNING, REVIEW, RELEARNING };
enum { AGAIN = 1, HARD, GOOD, EASY };
typedef struct {
    int64_t id, note, deck;
    int ord, state, step, reps, lapses;
    int64_t due, last;            // seconds, in the console's local time
    double stability, difficulty; // stability 0: never answered
} Card;
typedef struct { double retention; int learn[2], relearn; int max_days; bool fuzz; } Schedule; // steps in seconds

#define DAY 86400
int64_t day_of(int64_t time);    // the day changes at 4 in the morning, as in Anki
int64_t day_start(int64_t day);
// What each button would do: out[0] is AGAIN, out[3] is EASY.
void schedule(const Schedule *options, const Card *card, int64_t now, Card out[4]);
double sm2_difficulty(double interval, double ease);
void interval_text(const Card *card, int64_t now, char *out, size_t size);

// ---- the collection ----
typedef struct {
    int64_t id;
    char *name;       // whole name, A::B
    const char *leaf; // last part
    int depth;
    bool folded, parent;
    int fresh, learning, due, cards; // with the decks below it, after the daily limits
} Deck;
typedef struct { int new_per_day, reviews_per_day, retention, text_size, dark, autoplay, language; } Settings;
typedef struct { int today, minutes, streak, total, mature, young, fresh, right, answered; int past[84], next[14]; } Stats;

extern sqlite3 *db;
extern Settings settings;
bool store_open(const char *path); // false: see store_error
const char *store_error(void);
bool failed(void); // keeps the last trouble of the database for store_error; always false
void store_close(void);
void settings_save(void);
bool run(const char *sql);
sqlite3_stmt *query(const char *sql, const char *types, ...); // types: i int64, d double, s text
bool finish(sqlite3_stmt *statement); // steps once and frees
int64_t number(const char *sql, const char *types, ...);
void unicase(sqlite3 *database);

int decks_load(Deck **out, int64_t now);
void decks_free(Deck *decks, int count);
int64_t deck_make(const char *name); // finds it when it exists, makes its parents too
bool deck_rename(int64_t id, const char *name);
void deck_delete(int64_t id);
void deck_fold(int64_t id, bool folded);
bool card_load(int64_t id, Card *card);
int64_t note_add(int64_t deck, const char *front, const char *back, bool reversed);
int note_fields(int64_t note, char ***names, char ***values);
void fields_free(char **names, char **values, int count);
void note_set_field(int64_t note, int index, const char *text);
void note_delete(int64_t note);
void card_suspend(int64_t card);
void note_bury(int64_t note, int64_t now);
int deck_unsuspend(int64_t deck);
void stats_load(Stats *stats, int64_t now);

// ---- studying one deck ----
typedef struct { int64_t deck; int64_t *queue; int at, count, fresh; int undo; int64_t day; } Study;
void study_begin(Study *study, int64_t deck, int64_t now);
void study_end(Study *study);
bool study_next(Study *study, int64_t now, Card *card); // false: nothing left now
void study_counts(Study *study, int64_t now, int *fresh, int *learning, int *due);
bool study_answer(Study *study, const Card *before, const Card *after, int rating, int64_t now, int seconds);
int64_t study_undo(Study *study); // the card that is back, or 0
void study_drop(Study *study, int64_t now);

// ---- import ----
typedef struct { char message[200]; int notes, updated, cards, media, skipped, progress; } ImportResult; // progress: cards studied elsewhere since
typedef void (*Progress)(const char *stage, int done, int total);
// Progress of the cards themselves is taken over only when the package has it.
bool import_file(const char *path, const char *temporary, int64_t now, ImportResult *result, Progress progress);
void *media_read(const char *name, size_t *size); // malloc'ed, NULL when missing

// ---- export ----
typedef struct { char message[200]; int cards, answers; } ExportResult;
// Writes a deck with those below it, or everything (deck 0), as an .apkg file.
bool export_file(const char *path, const char *temporary, int64_t deck, int64_t now, ExportResult *result, Progress progress);

// ---- decks over Wi-Fi (web.c) ----
enum { WEB_CLIENTS = 5 };
typedef struct { int socket, state; int64_t seen, left; Str text; size_t sent; bool closing; void *file; char name[300], part[600]; } WebClient;
typedef struct {
    int socket, code, misses, files;  // files: how many came in
    bool stopped, receiving, changed; // stopped: too many wrong codes; changed: set for the screen, which clears it
    char name[300];                   // of the last file
    int64_t at, total;
    const char *incoming, *outgoing;  // folders
    WebClient clients[WEB_CLIENTS];
} Web;
bool web_start(Web *web, int port, int code, const char *incoming, const char *outgoing);
void web_step(Web *web); // often; never waits
void web_stop(Web *web);

// ---- zip ----
typedef struct { int number; uint32_t at, packed, size; uint16_t method; char name[24]; } ZipEntry;
typedef struct { void *file; ZipEntry *entries; int count; } Zip;
bool zip_open(Zip *zip, const char *path);
void zip_close(Zip *zip);
ZipEntry *zip_find(Zip *zip, const char *name);
// Unpacks to memory (out) or to a file (path), through zstd as well when the entry holds a zstd frame and zstd is set.
bool zip_unpack(void *file, const ZipEntry *entry, bool zstd, Str *out, const char *path, Progress progress);

// ---- a card as text ----
typedef struct { char *question, *answer, *css; } CardText;
bool card_text(int64_t card, CardText *out);
void card_text_free(CardText *text);
char *render_template(const char *format, char **names, char **values, int fields, int ord, bool cloze, bool answer, const char *front);

enum { RUN_TEXT, RUN_BREAK, RUN_IMAGE, RUN_RULE, RUN_ANSWER, RUN_SOUND };
enum { ALIGN_CENTER, ALIGN_LEFT, ALIGN_RIGHT };
#define NO_COLOR 0xFFFFFFFFu
typedef struct {
    uint8_t kind, bold, italic, underline, strike, align;
    int8_t script;   // 1 above the line, -1 below
    float size;      // 1 is normal
    uint32_t color;  // 0xRRGGBB or NO_COLOR
    char *text;      // text, or the name of the picture or sound
} Run;
typedef struct { Run *runs; int count, cap; } Page;
void html_parse(const char *html, const char *css, Page *page);
void page_free(Page *page);
