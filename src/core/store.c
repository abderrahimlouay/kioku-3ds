#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"

sqlite3 *db;
Settings settings = {20, 200, 90, 1, 0, 1, IN_ENGLISH};
static char error[200];

static const char SCHEMA[] =
    "CREATE TABLE IF NOT EXISTS settings(name TEXT PRIMARY KEY, value) WITHOUT ROWID;"
    "CREATE TABLE IF NOT EXISTS decks(id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE, folded INT NOT NULL DEFAULT 0);"
    "CREATE TABLE IF NOT EXISTS notetypes(id INTEGER PRIMARY KEY, name TEXT, cloze INT, css TEXT, fields TEXT);"
    "CREATE TABLE IF NOT EXISTS templates(notetype INT, ord INT, name TEXT, question TEXT, answer TEXT, PRIMARY KEY(notetype, ord)) WITHOUT ROWID;"
    "CREATE TABLE IF NOT EXISTS notes(id INTEGER PRIMARY KEY, guid TEXT NOT NULL UNIQUE, notetype INT, tags TEXT, fields TEXT);"
    "CREATE TABLE IF NOT EXISTS cards(id INTEGER PRIMARY KEY, note INT NOT NULL, deck INT NOT NULL, ord INT NOT NULL,"
    " state INT NOT NULL DEFAULT 0, step INT NOT NULL DEFAULT 0, due INT NOT NULL DEFAULT 0, last INT NOT NULL DEFAULT 0,"
    " stability REAL NOT NULL DEFAULT 0, difficulty REAL NOT NULL DEFAULT 0, reps INT NOT NULL DEFAULT 0, lapses INT NOT NULL DEFAULT 0,"
    " suspended INT NOT NULL DEFAULT 0, buried INT NOT NULL DEFAULT 0);"
    "CREATE UNIQUE INDEX IF NOT EXISTS cards_note ON cards(note, ord);"
    "CREATE INDEX IF NOT EXISTS cards_queue ON cards(deck, suspended, state, due, buried, note);"
    // Each answer keeps the card as it was before, for undo.
    "CREATE TABLE IF NOT EXISTS answers(id INTEGER PRIMARY KEY AUTOINCREMENT, card INT, day INT, time INT, rating INT, seconds INT,"
    " state INT, step INT, due INT, last INT, stability REAL, difficulty REAL, reps INT, lapses INT);"
    "CREATE INDEX IF NOT EXISTS answers_day ON answers(day, state, card);"
    "CREATE TABLE IF NOT EXISTS packages(id INTEGER PRIMARY KEY, path TEXT UNIQUE);"
    "CREATE TABLE IF NOT EXISTS media(name TEXT PRIMARY KEY, package INT, at INT, packed INT, size INT, method INT) WITHOUT ROWID;"
    "INSERT OR IGNORE INTO notetypes VALUES(1,'Basic',0,'','Front'||char(31)||'Back'),(2,'Basic (and reversed)',0,'','Front'||char(31)||'Back');"
    "INSERT OR IGNORE INTO templates VALUES(1,0,'Card 1','{{Front}}','{{FrontSide}}<hr id=answer>{{Back}}'),"
    "(2,0,'Card 1','{{Front}}','{{FrontSide}}<hr id=answer>{{Back}}'),(2,1,'Card 2','{{Back}}','{{FrontSide}}<hr id=answer>{{Front}}');";

const char *store_error(void) { return error; }
bool failed(void)
{
    // Every trouble with the card has the same text: the number tells them apart.
    int code = db ? sqlite3_extended_errcode(db) : 0;
    if ((code & 255) == SQLITE_IOERR) snprintf(error, sizeof error, "%s (%d)", sqlite3_errmsg(db), code);
    else snprintf(error, sizeof error, "%s", db ? sqlite3_errmsg(db) : "out of memory");
    return false;
}
bool run(const char *sql) { return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK || failed(); }

static sqlite3_stmt *prepare(const char *sql, const char *types, va_list v)
{
    sqlite3_stmt *s = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &s, NULL) != SQLITE_OK) { failed(); return NULL; }
    // Values that do not match their description would be stored wrongly without a word.
    if (*types && sqlite3_bind_parameter_count(s) != (int)strlen(types)) {
        snprintf(error, sizeof error, "wrong number of values: %s", sql);
        sqlite3_finalize(s);
        return NULL;
    }
    for (int i = 0; types[i]; i++) {
        if (types[i] == 'i') sqlite3_bind_int64(s, i + 1, va_arg(v, int64_t));
        else if (types[i] == 'd') sqlite3_bind_double(s, i + 1, va_arg(v, double));
        else sqlite3_bind_text(s, i + 1, va_arg(v, const char *), -1, SQLITE_TRANSIENT);
    }
    return s;
}
sqlite3_stmt *query(const char *sql, const char *types, ...)
{
    va_list v;
    va_start(v, types);
    sqlite3_stmt *s = prepare(sql, types, v);
    va_end(v);
    return s;
}
bool finish(sqlite3_stmt *s)
{
    if (!s) return false;
    int r = sqlite3_step(s);
    bool ok = r == SQLITE_ROW || r == SQLITE_DONE || failed();
    sqlite3_finalize(s);
    return ok;
}
int64_t number(const char *sql, const char *types, ...)
{
    va_list v;
    va_start(v, types);
    sqlite3_stmt *s = prepare(sql, types, v);
    va_end(v);
    int64_t n = s && sqlite3_step(s) == SQLITE_ROW ? sqlite3_column_int64(s, 0) : 0;
    sqlite3_finalize(s);
    return n;
}

static int compare(void *unused, int an, const void *a, int bn, const void *b)
{
    (void)unused;
    int r = sqlite3_strnicmp(a, b, an < bn ? an : bn);
    return r ? r : an - bn;
}
void unicase(sqlite3 *database) { sqlite3_create_collation(database, "unicase", SQLITE_UTF8, NULL, compare); }

static struct { const char *name; int *value; } saved[] = {
    {"new_per_day", &settings.new_per_day}, {"reviews_per_day", &settings.reviews_per_day}, {"retention", &settings.retention},
    {"text_size", &settings.text_size}, {"dark", &settings.dark}, {"autoplay", &settings.autoplay}, {"language", &settings.language}};

// Version 0.1 on the console stored the last numbers of an answer wrongly: "last" became 0, "difficulty" holds the bits of the
// real number read as a whole number, and "lapses" is missing. Undo then gave those to the card.
static double unmixed(double d)
{
    for (int i = 0; i < 9 && d > 1e15; i++) { int64_t bits = (int64_t)d; memcpy(&d, &bits, sizeof d); }
    return d;
}
static bool repair(void)
{
    if (!number("SELECT EXISTS(SELECT 1 FROM answers WHERE lapses IS NULL)", "")) return true;
    // What can be read from the rows themselves. A card was last seen at the answer before this one.
    bool ok = run("UPDATE answers SET last=coalesce((SELECT max(time) FROM answers b WHERE b.card=answers.card AND b.id<answers.id),"
        " CASE state WHEN 0 THEN 0 ELSE min(time,due-86400*max(1,CAST(stability AS INT))) END) WHERE lapses IS NULL;"
        "UPDATE cards SET last=coalesce((SELECT max(time) FROM answers WHERE card=cards.id),due-86400*max(1,CAST(stability AS INT))) WHERE state<>0 AND last<=0;"
        "UPDATE answers SET lapses=max(0,(SELECT lapses FROM cards WHERE id=answers.card)-(SELECT count(*) FROM answers b WHERE b.card=answers.card AND b.id>=answers.id AND b.state=2 AND b.rating=1)) WHERE lapses IS NULL;"
        "UPDATE answers SET lapses=0 WHERE lapses IS NULL");
    static const char *const TABLES[][2] = {{"SELECT id,difficulty FROM answers WHERE difficulty>1e15", "UPDATE answers SET difficulty=?2 WHERE id=?1"},
        {"SELECT id,difficulty FROM cards WHERE difficulty>1e15", "UPDATE cards SET difficulty=?2 WHERE id=?1"}};
    for (int i = 0; ok && i < 2; i++) {
        sqlite3_stmt *s = query(TABLES[i][0], "");
        while (ok && s && sqlite3_step(s) == SQLITE_ROW) ok = finish(query(TABLES[i][1], "id", sqlite3_column_int64(s, 0), unmixed(sqlite3_column_double(s, 1))));
        sqlite3_finalize(s);
    }
    // A card with all its answers here: go through them again, which also mends what an undo did to it.
    sqlite3_stmt *cards = query("SELECT id FROM cards c WHERE reps>0 AND reps=(SELECT count(*) FROM answers WHERE card=c.id) AND (SELECT state FROM answers WHERE card=c.id ORDER BY id LIMIT 1)=0", "");
    while (ok && cards && sqlite3_step(cards) == SQLITE_ROW) {
        Card c, next[4];
        Schedule o = {settings.retention / 100.0, {60, 600}, 600, 36500, true};
        if (!(ok = card_load(sqlite3_column_int64(cards, 0), &c))) break;
        c.state = NEW; c.step = c.reps = c.lapses = 0; c.last = 0; c.stability = c.difficulty = 0;
        sqlite3_stmt *s = query("SELECT id,rating,time,state,step,due FROM answers WHERE card=? ORDER BY id", "i", c.id);
        while (ok && s && sqlite3_step(s) == SQLITE_ROW) {
            int rating = sqlite3_column_int(s, 1);
            c.state = sqlite3_column_int(s, 3); c.step = sqlite3_column_int(s, 4); c.due = sqlite3_column_int64(s, 5);
            ok = rating >= AGAIN && rating <= EASY && finish(query("UPDATE answers SET last=?,stability=?,difficulty=?,reps=?,lapses=? WHERE id=?", "iddiii",
                c.last, c.stability, c.difficulty, (int64_t)c.reps, (int64_t)c.lapses, sqlite3_column_int64(s, 0)));
            if (ok) { schedule(&o, &c, sqlite3_column_int64(s, 2), next); c = next[rating - 1]; }
        }
        sqlite3_finalize(s);
        // When it comes back stays as they saw it on the button.
        ok = ok && finish(query("UPDATE cards SET last=?,stability=?,difficulty=?,lapses=? WHERE id=?", "iddii", c.last, c.stability, c.difficulty, (int64_t)c.lapses, c.id));
    }
    sqlite3_finalize(cards);
    return ok;
}

bool store_open(const char *path)
{
    if (sqlite3_open(path, &db) != SQLITE_OK) return failed();
    // One program, one card: no need to lock, and the journal file stays instead of being made for each answer.
    if (!run("PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=PERSIST; PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY; PRAGMA cache_size=-3000;")
        || !run("BEGIN") || !run(SCHEMA)
        // Since 0.2: when a note was written or changed on the console, 0 when it is as it was imported.
        || (!number("SELECT count(*) FROM pragma_table_info('notes') WHERE name='changed'", "") && !run("ALTER TABLE notes ADD COLUMN changed INT NOT NULL DEFAULT 0"))
        || !repair() || !run("COMMIT")) return false;
    for (size_t i = 0; i < sizeof saved / sizeof *saved; i++)
        *saved[i].value = (int)number("SELECT coalesce((SELECT value FROM settings WHERE name=?1),?2)", "si", saved[i].name, (int64_t)*saved[i].value);
    return true;
}
void store_close(void) { sqlite3_close(db); db = NULL; }

void settings_save(void)
{
    run("BEGIN");
    for (size_t i = 0; i < sizeof saved / sizeof *saved; i++)
        finish(query("INSERT OR REPLACE INTO settings VALUES(?,?)", "si", saved[i].name, (int64_t)*saved[i].value));
    run("COMMIT");
}

// ---- decks ----
#define SUBTREE "(SELECT id FROM decks WHERE id=?1 OR (name>=(SELECT name||'::' FROM decks WHERE id=?1) AND name<(SELECT name||':;' FROM decks WHERE id=?1)))"

static int by_name(const void *a, const void *b)
{
    // "::" sorts before everything, so that A::B follows A and not "A b".
    const unsigned char *p = (const unsigned char *)((const Deck *)a)->name, *q = (const unsigned char *)((const Deck *)b)->name;
    for (;; p++, q++) {
        int x = *p, y = *q;
        if (x == ':' && p[1] == ':') x = 1;
        if (y == ':' && q[1] == ':') y = 1;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return x - y;
        if (!x) return strcmp(((const Deck *)a)->name, ((const Deck *)b)->name);
        if (x == 1) { p++; q++; }
    }
}

static int least(int a, int b) { return a < b ? a : b; }
static int remaining(int total, int64_t done) { return done >= total ? 0 : total - (int)done; }

int decks_load(Deck **out, int64_t now)
{
    int count = 0, cap = 0;
    Deck *d = NULL;
    sqlite3_stmt *s = query("SELECT id,name,folded FROM decks", "");
    while (s && sqlite3_step(s) == SQLITE_ROW) {
        if (count == cap) {
            Deck *more = realloc(d, (cap = cap * 2 + 16) * sizeof *d);
            if (!more) break;
            d = more;
        }
        Deck *k = &d[count++];
        memset(k, 0, sizeof *k);
        k->id = sqlite3_column_int64(s, 0);
        k->name = strdup((const char *)sqlite3_column_text(s, 1));
        k->folded = sqlite3_column_int(s, 2);
        k->leaf = k->name;
        for (char *p; (p = strstr(k->leaf, "::")); k->depth++) k->leaf = p + 2;
    }
    sqlite3_finalize(s);
    if (count) qsort(d, count, sizeof *d, by_name);
    int64_t today = day_of(now);
    int *done_new = calloc(count + 1, sizeof(int)), *done_due = calloc(count + 1, sizeof(int));
    if (!done_new || !done_due) { free(done_new); free(done_due); *out = d; return count; }
    sqlite3_stmt *q[5] = {
        query("SELECT count(*) FROM (SELECT DISTINCT note FROM cards WHERE deck=?1 AND suspended=0 AND state=0 AND buried<?2 LIMIT 999)", ""),
        query("SELECT count(*) FROM cards WHERE deck=?1 AND suspended=0 AND state IN(1,3)", ""),
        query("SELECT count(*) FROM (SELECT DISTINCT note FROM cards WHERE deck=?1 AND suspended=0 AND state=2 AND due<=?3 AND buried<?2 LIMIT 9999)", ""),
        query("SELECT count(*) FROM cards WHERE deck=?1", ""), NULL};
    for (int i = 0; i < count; i++) {
        int *to[] = {&d[i].fresh, &d[i].learning, &d[i].due, &d[i].cards};
        for (int j = 0; j < 4; j++) {
            if (!q[j]) continue;
            sqlite3_bind_int64(q[j], 1, d[i].id);
            sqlite3_bind_int64(q[j], 2, today);
            sqlite3_bind_int64(q[j], 3, now);
            if (sqlite3_step(q[j]) == SQLITE_ROW) *to[j] = sqlite3_column_int(q[j], 0);
            sqlite3_reset(q[j]);
        }
    }
    for (int j = 0; j < 4; j++) sqlite3_finalize(q[j]);
    s = query("SELECT c.deck, a.state, count(*) FROM answers a JOIN cards c ON c.id=a.card WHERE a.day=? AND a.state IN(0,2) GROUP BY 1,2", "i", today);
    while (s && sqlite3_step(s) == SQLITE_ROW)
        for (int i = 0; i < count; i++) if (d[i].id == sqlite3_column_int64(s, 0))
            (sqlite3_column_int(s, 1) ? done_due : done_new)[i] = sqlite3_column_int(s, 2);
    sqlite3_finalize(s);
    // Children come right after their parent; add them up from the end.
    for (int i = count - 1; i >= 0; i--) {
        for (int j = i + 1; j < count && d[j].depth > d[i].depth; j++) {
            d[i].parent = true;
            if (d[j].depth != d[i].depth + 1) continue;
            d[i].fresh += d[j].fresh; d[i].learning += d[j].learning; d[i].due += d[j].due; d[i].cards += d[j].cards;
            done_new[i] += done_new[j]; done_due[i] += done_due[j];
        }
    }
    for (int i = 0; i < count; i++) {
        d[i].fresh = least(d[i].fresh, remaining(settings.new_per_day, done_new[i]));
        d[i].due = least(d[i].due, remaining(settings.reviews_per_day, done_due[i]));
    }
    free(done_new); free(done_due);
    *out = d;
    return count;
}
void decks_free(Deck *d, int count)
{
    for (int i = 0; i < count; i++) free(d[i].name);
    free(d);
}

int64_t deck_make(const char *name)
{
    char part[512];
    int64_t id = 0;
    for (size_t i = 0; ; i++) {
        if (name[i] && !(name[i] == ':' && name[i + 1] == ':')) continue;
        snprintf(part, sizeof part, "%.*s", (int)i, name);
        if (i) {
            finish(query("INSERT OR IGNORE INTO decks(name) VALUES(?)", "s", part));
            id = number("SELECT id FROM decks WHERE name=?", "s", part);
        }
        if (!name[i]) return id;
        i++;
    }
}
bool deck_rename(int64_t id, const char *name)
{
    int64_t other = number("SELECT id FROM decks WHERE name=?", "s", name);
    if (!*name || (other && other != id)) return false;
    sqlite3_stmt *s = query("SELECT name FROM decks WHERE id=?", "i", id);
    char old[512] = "";
    if (s && sqlite3_step(s) == SQLITE_ROW) snprintf(old, sizeof old, "%s", sqlite3_column_text(s, 0));
    sqlite3_finalize(s);
    size_t n = strlen(old);
    if (!n || (!strncmp(name, old, n) && !strncmp(name + n, "::", 2))) return false; // not into itself
    run("BEGIN");
    bool ok = finish(query("UPDATE decks SET name=?2||substr(name,length(?3)+1) WHERE id IN " SUBTREE, "iss", id, name, old));
    char parent[512];
    snprintf(parent, sizeof parent, "%s", name);
    char *cut = NULL;
    for (char *p = parent; (p = strstr(p, "::")); p += 2) cut = p;
    if (cut) { *cut = 0; deck_make(parent); }
    run(ok ? "COMMIT" : "ROLLBACK");
    return ok;
}
void deck_delete(int64_t id)
{
    run("BEGIN");
    finish(query("DELETE FROM answers WHERE card IN (SELECT id FROM cards WHERE deck IN " SUBTREE ")", "i", id));
    run("CREATE TEMP TABLE gone(note INTEGER PRIMARY KEY)");
    finish(query("INSERT OR IGNORE INTO gone SELECT note FROM cards WHERE deck IN " SUBTREE, "i", id));
    finish(query("DELETE FROM cards WHERE deck IN " SUBTREE, "i", id));
    run("DELETE FROM notes WHERE id IN (SELECT note FROM gone) AND NOT EXISTS (SELECT 1 FROM cards WHERE note=notes.id)");
    finish(query("DELETE FROM decks WHERE id IN " SUBTREE, "i", id));
    run("DROP TABLE gone");
    run("COMMIT");
}
void deck_fold(int64_t id, bool folded) { finish(query("UPDATE decks SET folded=? WHERE id=?", "ii", (int64_t)folded, id)); }
int deck_unsuspend(int64_t deck)
{
    finish(query("UPDATE cards SET suspended=0 WHERE suspended=1 AND deck IN " SUBTREE, "i", deck));
    return sqlite3_changes(db);
}

// ---- notes and cards ----
bool card_load(int64_t id, Card *c)
{
    sqlite3_stmt *s = query("SELECT note,deck,ord,state,step,due,last,stability,difficulty,reps,lapses FROM cards WHERE id=?", "i", id);
    bool ok = s && sqlite3_step(s) == SQLITE_ROW;
    if (ok) *c = (Card){.id = id, .note = sqlite3_column_int64(s, 0), .deck = sqlite3_column_int64(s, 1), .ord = sqlite3_column_int(s, 2),
        .state = sqlite3_column_int(s, 3), .step = sqlite3_column_int(s, 4), .due = sqlite3_column_int64(s, 5), .last = sqlite3_column_int64(s, 6),
        .stability = sqlite3_column_double(s, 7), .difficulty = sqlite3_column_double(s, 8), .reps = sqlite3_column_int(s, 9), .lapses = sqlite3_column_int(s, 10)};
    sqlite3_finalize(s);
    return ok;
}

int64_t note_add(int64_t deck, const char *front, const char *back, bool reversed)
{
    run("BEGIN");
    bool ok = finish(query("INSERT INTO notes(guid,notetype,tags,fields,changed) VALUES(lower(hex(randomblob(8))),?,'',?||char(31)||?,unixepoch())", "iss", (int64_t)(reversed ? 2 : 1), front, back));
    int64_t note = sqlite3_last_insert_rowid(db);
    for (int ord = 0; ok && ord <= reversed; ord++)
        ok = finish(query("INSERT INTO cards(note,deck,ord,due) VALUES(?,?,?,(SELECT coalesce(max(due),0)+1 FROM cards WHERE deck=?2 AND suspended=0 AND state=0))", "iii", note, deck, (int64_t)ord));
    run(ok ? "COMMIT" : "ROLLBACK");
    return ok ? note : 0;
}

static int split(const char *text, char ***out)
{
    int n = 1, i = 0;
    for (const char *p = text; *p; p++) n += *p == 31;
    char **v = calloc(n, sizeof *v);
    for (const char *p = text; v && i < n; i++) {
        size_t length = strcspn(p, "\x1f");
        v[i] = strndup(p, length);
        p += length + (p[length] != 0);
    }
    *out = v;
    return v ? n : 0;
}
int note_fields(int64_t note, char ***names, char ***values)
{
    *names = *values = NULL;
    sqlite3_stmt *s = query("SELECT t.fields, n.fields FROM notes n JOIN notetypes t ON t.id=n.notetype WHERE n.id=?", "i", note);
    int count = 0;
    if (s && sqlite3_step(s) == SQLITE_ROW) {
        count = split((const char *)sqlite3_column_text(s, 0), names);
        int have = split((const char *)sqlite3_column_text(s, 1), values);
        if (have != count) {
            char **v = calloc(count + 1, sizeof *v);
            for (int i = 0; i < count; i++) v[i] = i < have ? (*values)[i] : strdup("");
            for (int i = count; i < have; i++) free((*values)[i]);
            free(*values);
            *values = v;
        }
    }
    sqlite3_finalize(s);
    return count;
}
void fields_free(char **names, char **values, int count)
{
    for (int i = 0; i < count; i++) { free(names[i]); free(values[i]); }
    free(names); free(values);
}
void note_set_field(int64_t note, int index, const char *text)
{
    char **names, **values;
    int count = note_fields(note, &names, &values);
    Str s = {0};
    for (int i = 0; i < count; i++) {
        if (i) str_putc(&s, 31);
        str_puts(&s, i == index ? text : values[i]);
    }
    if (count) finish(query("UPDATE notes SET fields=?,changed=unixepoch() WHERE id=?", "si", s.p ? s.p : "", note));
    str_free(&s);
    fields_free(names, values, count);
}
void note_delete(int64_t note)
{
    run("BEGIN");
    finish(query("DELETE FROM answers WHERE card IN (SELECT id FROM cards WHERE note=?)", "i", note));
    finish(query("DELETE FROM cards WHERE note=?", "i", note));
    finish(query("DELETE FROM notes WHERE id=?", "i", note));
    run("COMMIT");
}
void card_suspend(int64_t card) { finish(query("UPDATE cards SET suspended=1 WHERE id=?", "i", card)); }
void note_bury(int64_t note, int64_t now) { finish(query("UPDATE cards SET buried=? WHERE note=?", "ii", day_of(now), note)); }

void stats_load(Stats *t, int64_t now)
{
    memset(t, 0, sizeof *t);
    int64_t today = day_of(now);
    t->today = (int)number("SELECT count(*) FROM answers WHERE day=?", "i", today);
    t->minutes = (int)((number("SELECT sum(seconds) FROM answers WHERE day=?", "i", today) + 30) / 60);
    t->total = (int)number("SELECT count(*) FROM cards", "");
    t->fresh = (int)number("SELECT count(*) FROM cards WHERE state=0", "");
    t->mature = (int)number("SELECT count(*) FROM cards WHERE state=2 AND stability>=21", "");
    t->young = t->total - t->fresh - t->mature;
    t->answered = (int)number("SELECT count(*) FROM answers WHERE day>? AND state=2", "i", today - 30);
    t->right = (int)number("SELECT count(*) FROM answers WHERE day>? AND state=2 AND rating>1", "i", today - 30);
    sqlite3_stmt *s = query("SELECT day,count(*) FROM answers GROUP BY day ORDER BY day DESC", "");
    int64_t expect = today;
    while (s && sqlite3_step(s) == SQLITE_ROW) {
        int64_t day = sqlite3_column_int64(s, 0), ago = today - day;
        if (ago >= 0 && ago < 84) t->past[ago] = sqlite3_column_int(s, 1);
        if (day == today - 1 && expect == today) expect = day; // nothing yet today: the streak still holds
        if (day == expect) { t->streak++; expect--; }
    }
    sqlite3_finalize(s);
    s = query("SELECT due FROM cards WHERE state=2 AND suspended=0 AND due<?", "i", day_start(today + 14));
    while (s && sqlite3_step(s) == SQLITE_ROW) {
        int64_t d = day_of(sqlite3_column_int64(s, 0)) - today;
        t->next[d < 0 ? 0 : d]++;
    }
    sqlite3_finalize(s);
}

// ---- studying ----
static int collect(const char *sql, int64_t deck, int64_t now, int limit, int64_t **ids, int64_t *notes, int *used)
{
    int n = 0;
    *ids = malloc((limit + 1) * sizeof **ids);
    sqlite3_stmt *s = query(sql, "iii", deck, now, day_of(now));
    while (*ids && n < limit && s && sqlite3_step(s) == SQLITE_ROW) {
        int64_t note = sqlite3_column_int64(s, 1);
        bool seen = false;
        for (int i = 0; i < *used && !seen; i++) seen = notes[i] == note;
        if (seen) continue; // the other cards of a note wait for another day
        notes[(*used)++] = note;
        (*ids)[n++] = sqlite3_column_int64(s, 0);
    }
    sqlite3_finalize(s);
    return n;
}

void study_begin(Study *t, int64_t deck, int64_t now)
{
    int undo = t->deck == deck ? t->undo : 0;
    free(t->queue);
    memset(t, 0, sizeof *t);
    t->deck = deck; t->undo = undo; t->day = day_of(now);
    int64_t done[2];
    for (int i = 0; i < 2; i++)
        done[i] = number("SELECT count(*) FROM answers a JOIN cards c ON c.id=a.card WHERE a.day=?2 AND a.state=?3 AND c.deck IN " SUBTREE, "iii", deck, t->day, (int64_t)(i * 2));
    int most_new = remaining(settings.new_per_day, done[0]), most_due = remaining(settings.reviews_per_day, done[1]), used = 0;
    int64_t *notes = malloc((most_new + most_due + 1) * sizeof *notes), *fresh = NULL, *due = NULL;
    if (!notes) return;
    int dues = collect("SELECT id,note FROM cards WHERE deck IN " SUBTREE " AND suspended=0 AND state=2 AND due<=?2 AND buried<?3 ORDER BY due,(id*7919)%10007", deck, now, most_due, &due, notes, &used);
    int news = collect("SELECT id,note FROM cards WHERE deck IN " SUBTREE " AND suspended=0 AND state=0 AND buried<?3 ORDER BY due,note,ord", deck, now, most_new, &fresh, notes, &used);
    t->queue = malloc((dues + news + 1) * sizeof *t->queue);
    if (t->queue && fresh && due) {
        // New cards are spread evenly between the reviews.
        for (int i = 0, a = 0, b = 0; i < dues + news; i++)
            t->queue[i] = b >= dues || (a < news && (int64_t)a * (dues + 1) <= (int64_t)b * (news + 1) && b > 0) ? fresh[a++] : due[b++];
        t->count = dues + news;
        t->fresh = news;
    }
    free(notes); free(fresh); free(due);
}
void study_end(Study *t) { free(t->queue); memset(t, 0, sizeof *t); }

static int64_t learning_card(Study *t, int64_t until)
{
    return number("SELECT id FROM cards WHERE deck IN " SUBTREE " AND suspended=0 AND state IN(1,3) AND due<=?2 ORDER BY due LIMIT 1", "ii", t->deck, until);
}
bool study_next(Study *t, int64_t now, Card *card)
{
    if (day_of(now) != t->day) study_begin(t, t->deck, now);
    int64_t id = learning_card(t, now);
    if (id && card_load(id, card)) return true;
    while (t->at < t->count) {
        if (card_load(t->queue[t->at], card) && (card->state == NEW || card->state == REVIEW)
            && !number("SELECT suspended OR buried>=?2 FROM cards WHERE id=?1", "ii", card->id, t->day)) return true;
        if (t->at < t->count && card->state == NEW) t->fresh -= t->fresh > 0;
        t->at++;
    }
    id = learning_card(t, now + 20 * 60); // nothing else to do: do not make them wait
    return id && card_load(id, card);
}
void study_counts(Study *t, int64_t now, int *fresh, int *learning, int *due)
{
    *fresh = t->fresh;
    *due = t->count - t->at - t->fresh;
    if (*due < 0) *due = 0;
    *learning = (int)number("SELECT count(*) FROM cards WHERE deck IN " SUBTREE " AND suspended=0 AND state IN(1,3) AND due<?2", "ii", t->deck, day_start(day_of(now) + 1));
}

static bool card_save(const Card *c)
{
    return finish(query("UPDATE cards SET state=?,step=?,due=?,last=?,stability=?,difficulty=?,reps=?,lapses=? WHERE id=?", "iiiiddiii",
        (int64_t)c->state, (int64_t)c->step, c->due, c->last, c->stability, c->difficulty, (int64_t)c->reps, (int64_t)c->lapses, c->id));
}
bool study_answer(Study *t, const Card *b, const Card *a, int rating, int64_t now, int seconds)
{
    if (!run("BEGIN")) return false;
    bool ok = finish(query("INSERT INTO answers(card,day,time,rating,seconds,state,step,due,last,stability,difficulty,reps,lapses) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)",
        "iiiiiiiiiddii", b->id, day_of(now), now, (int64_t)rating, (int64_t)seconds, (int64_t)b->state, (int64_t)b->step, b->due, b->last, b->stability, b->difficulty, (int64_t)b->reps, (int64_t)b->lapses));
    ok = ok && card_save(a);
    ok = ok && finish(query("UPDATE cards SET buried=? WHERE note=? AND id<>? AND state IN(0,2)", "iii", day_of(now), b->note, b->id));
    if (!ok || !run("COMMIT")) { sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL); return false; }
    if (t->at < t->count && t->queue[t->at] == b->id) {
        t->at++;
        if (b->state == NEW) t->fresh--;
    }
    t->undo++;
    return true;
}
int64_t study_undo(Study *t)
{
    if (!t->undo) return 0;
    sqlite3_stmt *s = query("SELECT id,card,state,step,due,last,stability,difficulty,reps,lapses,day FROM answers ORDER BY id DESC LIMIT 1", "");
    if (!s || sqlite3_step(s) != SQLITE_ROW) { sqlite3_finalize(s); t->undo = 0; return 0; }
    int64_t row = sqlite3_column_int64(s, 0), day = sqlite3_column_int64(s, 10);
    Card c = {.id = sqlite3_column_int64(s, 1), .state = sqlite3_column_int(s, 2), .step = sqlite3_column_int(s, 3), .due = sqlite3_column_int64(s, 4),
        .last = sqlite3_column_int64(s, 5), .stability = sqlite3_column_double(s, 6), .difficulty = sqlite3_column_double(s, 7),
        .reps = sqlite3_column_int(s, 8), .lapses = sqlite3_column_int(s, 9)};
    sqlite3_finalize(s);
    run("BEGIN");
    bool ok = card_save(&c) && finish(query("DELETE FROM answers WHERE id=?", "i", row))
        && finish(query("UPDATE cards SET buried=0 WHERE buried=? AND note=(SELECT note FROM cards WHERE id=?)", "ii", day, c.id));
    run(ok ? "COMMIT" : "ROLLBACK");
    if (!ok) return 0;
    t->undo--;
    if (t->at > 0 && t->queue[t->at - 1] == c.id) {
        t->at--;
        if (c.state == NEW) t->fresh++;
    }
    return c.id;
}
void study_drop(Study *t, int64_t now) // after a card was deleted, buried or suspended
{
    t->undo = 0;
    study_begin(t, t->deck, now);
}
