// Reads Anki packages (.apkg, .colpkg) of every version, and text files with one card on each line.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"

static ImportResult *result;
static Progress show;
static bool fail(const char *text) { snprintf(result->message, sizeof result->message, "%s", text); return false; }

// ---- the few protobuf fields we need ----
typedef struct { const uint8_t *p, *end; } Bytes;
static uint64_t varint(Bytes *b)
{
    uint64_t v = 0;
    for (int shift = 0; b->p < b->end && shift < 64; shift += 7) {
        uint8_t c = *b->p++;
        v |= (uint64_t)(c & 127) << shift;
        if (!(c & 128)) break;
    }
    return v;
}
static int field(Bytes *b, uint64_t *value, Bytes *inner) // its number, or 0 at the end
{
    if (b->p >= b->end) return 0;
    uint64_t key = varint(b);
    *inner = (Bytes){NULL, NULL}; *value = 0;
    size_t left = b->end - b->p, n = 0;
    switch (key & 7) {
    case 0: *value = varint(b); return (int)(key >> 3);
    case 1: n = 8; break;
    case 5: n = 4; break;
    case 2: n = varint(b); left = b->end - b->p; break;
    default: return 0;
    }
    if (n > left) return 0;
    *inner = (Bytes){b->p, b->p + n};
    b->p += n;
    return (int)(key >> 3);
}
static char *blob_text(sqlite3_stmt *s, int column, int wanted, uint64_t *number)
{
    const uint8_t *p = sqlite3_column_blob(s, column);
    Bytes b = {p, p + sqlite3_column_bytes(s, column)}, in;
    uint64_t v;
    char *text = NULL;
    for (int f; p && (f = field(&b, &v, &in)); ) if (f == wanted) {
        if (number) *number = v;
        else { free(text); text = strndup((const char *)in.p, in.end - in.p); }
    }
    return text ? text : number ? NULL : strdup("");
}

// ---- old number -> new number ----
typedef struct { int64_t from, to; int extra; } Pair;
typedef struct { Pair *p; int n, cap; } Map;
static void map_put(Map *m, int64_t from, int64_t to, int extra)
{
    if (m->n == m->cap) {
        Pair *p = realloc(m->p, (m->cap * 2 + 64) * sizeof *p);
        if (!p) return;
        m->p = p; m->cap = m->cap * 2 + 64;
    }
    m->p[m->n++] = (Pair){from, to, extra};
}
static int by_from(const void *a, const void *b)
{
    int64_t x = ((const Pair *)a)->from, y = ((const Pair *)b)->from;
    return x < y ? -1 : x > y;
}
static Pair *map_get(Map *m, int64_t from)
{
    Pair key = {from, 0, 0};
    return m->n ? bsearch(&key, m->p, m->n, sizeof key, by_from) : NULL;
}

static sqlite3_stmt *ask(sqlite3 *source, const char *sql)
{
    sqlite3_stmt *s = NULL;
    return sqlite3_prepare_v2(source, sql, -1, &s, NULL) == SQLITE_OK ? s : NULL;
}
static int64_t one(sqlite3 *source, const char *sql)
{
    sqlite3_stmt *s = ask(source, sql);
    int64_t n = s && sqlite3_step(s) == SQLITE_ROW ? sqlite3_column_int64(s, 0) : 0;
    sqlite3_finalize(s);
    return n;
}
static const char *text_at(sqlite3_stmt *s, int column)
{
    const char *t = (const char *)sqlite3_column_text(s, column);
    return t ? t : "";
}

static void take_decks(sqlite3 *source, bool modern, Map *decks)
{
    sqlite3_stmt *s = ask(source, modern ? "SELECT id, replace(name, char(31), '::') FROM decks"
        : "SELECT CAST(j.key AS INT), json_extract(j.value,'$.name') FROM col, json_each(col.decks) j");
    while (s && sqlite3_step(s) == SQLITE_ROW) {
        // Only decks that hold something: an empty Default comes with every package.
        char sql[120];
        int64_t id = sqlite3_column_int64(s, 0);
        snprintf(sql, sizeof sql, "SELECT EXISTS(SELECT 1 FROM cards WHERE did=%lld OR odid=%lld)", (long long)id, (long long)id);
        if (one(source, sql)) map_put(decks, id, deck_make(text_at(s, 1)), 0);
    }
    sqlite3_finalize(s);
    if (decks->n) qsort(decks->p, decks->n, sizeof *decks->p, by_from);
}

static bool same_fields(int64_t id, const char *fields)
{
    return number("SELECT count(*) FROM notetypes WHERE id=? AND fields=?", "is", id, fields) > 0;
}
static void take_notetypes(sqlite3 *source, bool modern, Map *types)
{
    sqlite3_stmt *s = ask(source, modern ? "SELECT id, name, config FROM notetypes"
        : "SELECT CAST(j.key AS INT), json_extract(j.value,'$.name'), json_extract(j.value,'$.type'), json_extract(j.value,'$.css') FROM col, json_each(col.models) j");
    sqlite3_stmt *f = ask(source, modern ? "SELECT name FROM fields WHERE ntid=? ORDER BY ord"
        : "SELECT json_extract(f.value,'$.name') FROM col, json_each(col.models) j, json_each(j.value,'$.flds') f WHERE j.key=CAST(? AS TEXT) ORDER BY json_extract(f.value,'$.ord')");
    sqlite3_stmt *t = ask(source, modern ? "SELECT ord, name, config FROM templates WHERE ntid=?"
        : "SELECT json_extract(t.value,'$.ord'), json_extract(t.value,'$.name'), json_extract(t.value,'$.qfmt'), json_extract(t.value,'$.afmt')"
          " FROM col, json_each(col.models) j, json_each(j.value,'$.tmpls') t WHERE j.key=CAST(? AS TEXT)");
    while (s && f && t && sqlite3_step(s) == SQLITE_ROW) {
        int64_t from = sqlite3_column_int64(s, 0), id = from;
        uint64_t cloze = 0;
        char *css;
        if (modern) { blob_text(s, 2, 1, &cloze); css = blob_text(s, 2, 3, NULL); }
        else { cloze = sqlite3_column_int(s, 2); css = strdup(text_at(s, 3)); }
        Str fields = {0};
        sqlite3_bind_int64(f, 1, from);
        while (sqlite3_step(f) == SQLITE_ROW) {
            if (fields.p) str_putc(&fields, 31);
            str_puts(&fields, text_at(f, 0));
        }
        sqlite3_reset(f);
        // The same number with other fields is another note type that happens to share it.
        while (id < 3 || (number("SELECT count(*) FROM notetypes WHERE id=?", "i", id) && !same_fields(id, fields.p ? fields.p : ""))) id += 1000003;
        finish(query("INSERT OR REPLACE INTO notetypes VALUES(?,?,?,?,?)", "isiss", id, text_at(s, 1), (int64_t)cloze, css, fields.p ? fields.p : ""));
        finish(query("DELETE FROM templates WHERE notetype=?", "i", id));
        sqlite3_bind_int64(t, 1, from);
        while (sqlite3_step(t) == SQLITE_ROW) {
            char *q = modern ? blob_text(t, 2, 1, NULL) : strdup(text_at(t, 2)), *a = modern ? blob_text(t, 2, 2, NULL) : strdup(text_at(t, 3));
            finish(query("INSERT OR REPLACE INTO templates VALUES(?,?,?,?,?)", "iisss", id, sqlite3_column_int64(t, 0), text_at(t, 1), q, a));
            free(q); free(a);
        }
        sqlite3_reset(t);
        map_put(types, from, id, (int)cloze);
        free(css); str_free(&fields);
    }
    sqlite3_finalize(s); sqlite3_finalize(f); sqlite3_finalize(t);
    if (types->n) qsort(types->p, types->n, sizeof *types->p, by_from);
}

static bool take_notes(sqlite3 *source, Map *types, Map *notes)
{
    int total = (int)one(source, "SELECT count(*) FROM notes"), done = 0;
    sqlite3_stmt *s = ask(source, "SELECT id, guid, mid, tags, flds, mod FROM notes ORDER BY id");
    sqlite3_stmt *find = query("SELECT id FROM notes WHERE guid=?", "");
    sqlite3_stmt *add = query("INSERT INTO notes(guid,notetype,tags,fields) VALUES(?,?,?,?)", "");
    // A note that was changed on the console after that stays as it is.
    sqlite3_stmt *change = query("UPDATE notes SET notetype=?2,tags=?3,fields=?4,changed=0 WHERE id=?1 AND changed<=?5", "");
    bool ok = s && find && add && change;
    while (ok && sqlite3_step(s) == SQLITE_ROW) {
        if (show && done % 100 == 0) show("Notes", done, total);
        done++;
        Pair *type = map_get(types, sqlite3_column_int64(s, 2));
        if (!type) { result->skipped++; continue; }
        const char *guid = text_at(s, 1);
        int64_t id;
        sqlite3_bind_text(find, 1, guid, -1, SQLITE_STATIC);
        bool old = sqlite3_step(find) == SQLITE_ROW;
        if (old) id = sqlite3_column_int64(find, 0);
        sqlite3_reset(find);
        sqlite3_stmt *w = old ? change : add;
        if (old) sqlite3_bind_int64(w, 1, id); else sqlite3_bind_text(w, 1, guid, -1, SQLITE_STATIC);
        sqlite3_bind_int64(w, 2, type->to);
        sqlite3_bind_text(w, 3, text_at(s, 3), -1, SQLITE_STATIC);
        sqlite3_bind_text(w, 4, text_at(s, 4), -1, SQLITE_STATIC);
        if (old) sqlite3_bind_int64(w, 5, sqlite3_column_int64(s, 5));
        ok = sqlite3_step(w) == SQLITE_DONE;
        sqlite3_reset(w);
        if (!old) id = sqlite3_last_insert_rowid(db);
        map_put(notes, sqlite3_column_int64(s, 0), id, old);
        if (old) result->updated++; else result->notes++;
    }
    sqlite3_finalize(s); sqlite3_finalize(find); sqlite3_finalize(add); sqlite3_finalize(change);
    return ok;
}

static bool take_cards(sqlite3 *source, Map *decks, Map *notes, int64_t now)
{
    int total = (int)one(source, "SELECT count(*) FROM cards"), done = 0;
    int64_t base = number("SELECT coalesce(max(due),0) FROM cards WHERE state=0", "") + 1, first = one(source, "SELECT coalesce(min(due),0) FROM cards WHERE type=0");
    // Its calendar starts at 4 in the morning somewhere on earth, given in universal time: the nearest day is the one meant.
    int64_t start = day_of(one(source, "SELECT crt FROM col") + DAY / 2);
    sqlite3_stmt *s = ask(source, "SELECT nid, CASE WHEN odid<>0 THEN odid ELSE did END, ord, type, queue, CASE WHEN odid<>0 AND odue<>0 THEN odue ELSE due END, ivl, factor, reps, lapses,"
        " CASE WHEN json_valid(data) THEN json_extract(data,'$.s') END, CASE WHEN json_valid(data) THEN json_extract(data,'$.d') END FROM cards ORDER BY id");
    // A card that is already here keeps its progress, unless it has none or was studied elsewhere on a later day.
    sqlite3_stmt *add = query("INSERT INTO cards(note,deck,ord,state,due,last,stability,difficulty,reps,lapses,suspended) VALUES(?,?,?,?,?,?,?,?,?,?,?)"
        " ON CONFLICT(note,ord) DO UPDATE SET state=excluded.state,due=excluded.due,last=excluded.last,stability=excluded.stability,"
        " difficulty=excluded.difficulty,reps=excluded.reps,lapses=excluded.lapses,suspended=excluded.suspended WHERE excluded.reps>cards.reps AND (cards.reps=0 OR excluded.last>cards.last)", "");
    bool ok = s && add;
    while (ok && sqlite3_step(s) == SQLITE_ROW) {
        if (show && done % 100 == 0) show("Cards", done, total);
        done++;
        Pair *note = map_get(notes, sqlite3_column_int64(s, 0)), *deck = map_get(decks, sqlite3_column_int64(s, 1));
        if (!note || !deck) { result->skipped++; continue; }
        int type = sqlite3_column_int(s, 3), interval = sqlite3_column_int(s, 6);
        double ease = sqlite3_column_int(s, 7) / 1000.0, stability = sqlite3_column_double(s, 10), difficulty = sqlite3_column_double(s, 11);
        int64_t due = sqlite3_column_int64(s, 5), last = 0;
        if (type == NEW) { due = base + due - first; stability = difficulty = 0; }
        else {
            if (type == REVIEW) { due = day_start(start + due); last = due - (int64_t)(interval > 0 ? interval : 1) * DAY; }
            else { due = now; last = now - DAY; }
            if (last > now) last = now;
            if (stability <= 0 && type != LEARNING) { stability = interval > 0 ? interval : 1; difficulty = sm2_difficulty(stability, ease > 1.2 ? ease : 2.5); }
        }
        int64_t v[] = {note->to, deck->to, sqlite3_column_int64(s, 2), type, due, last, 0, 0, sqlite3_column_int64(s, 8), sqlite3_column_int64(s, 9), sqlite3_column_int(s, 4) == -1};
        for (int i = 0; i < 11; i++) if (i != 6 && i != 7) sqlite3_bind_int64(add, i + 1, v[i]);
        sqlite3_bind_double(add, 7, stability);
        sqlite3_bind_double(add, 8, difficulty);
        ok = sqlite3_step(add) == SQLITE_DONE;
        if (!note->extra) result->cards++;
        else if (ok && sqlite3_changes(db)) { if (number("SELECT reps FROM cards WHERE note=? AND ord=?", "ii", v[0], v[2])) result->progress++; else result->cards++; }
        sqlite3_reset(add);
    }
    sqlite3_finalize(s); sqlite3_finalize(add);
    return ok;
}

static int by_number(const void *a, const void *b) { return ((const ZipEntry *)a)->number - ((const ZipEntry *)b)->number; }

// Pictures and sounds stay inside the package; only where to find them is written down.
static void take_media(Zip *zip, const char *path)
{
    ZipEntry *list = zip_find(zip, "media");
    Str s = {0};
    if (!list || !zip_unpack(zip->file, list, true, &s, NULL, NULL) || !s.n) { str_free(&s); return; }
    finish(query("INSERT OR IGNORE INTO packages(path) VALUES(?)", "s", path));
    int64_t package = number("SELECT id FROM packages WHERE path=?", "s", path);
    finish(query("DELETE FROM media WHERE package=?", "i", package));
    qsort(zip->entries, zip->count, sizeof *zip->entries, by_number);
    sqlite3_stmt *add = query("INSERT OR REPLACE INTO media VALUES(?,?,?,?,?,?)", "");
    sqlite3_stmt *json = s.p[0] == '{' ? query("SELECT CAST(key AS INT), value FROM json_each(?)", "s", s.p) : NULL;
    Bytes b = {(uint8_t *)s.p, (uint8_t *)s.p + s.n}, in, sub;
    uint64_t v;
    for (int index = 0; add; index++) {
        int file = index;
        const char *name = NULL;
        int length = 0;
        if (json) {
            if (sqlite3_step(json) != SQLITE_ROW) break;
            file = sqlite3_column_int(json, 0); name = text_at(json, 1); length = (int)strlen(name);
        } else {
            int f = s.p[0] == '{' ? 0 : field(&b, &v, &in);
            if (!f) break;
            if (f != 1) { index--; continue; }
            for (int g; (g = field(&in, &v, &sub)); ) {
                if (g == 1) { name = (const char *)sub.p; length = (int)(sub.end - sub.p); }
                if (g == 255) file = (int)v;
            }
        }
        ZipEntry key = {.number = file}, *z = bsearch(&key, zip->entries, zip->count, sizeof key, by_number);
        if (show && index % 200 == 0) show("Pictures and sounds", index, zip->count);
        if (!z || !name) continue;
        sqlite3_bind_text(add, 1, name, length, SQLITE_STATIC);
        int64_t numbers[] = {package, z->at, z->packed, z->size, z->method};
        for (int i = 0; i < 5; i++) sqlite3_bind_int64(add, i + 2, numbers[i]);
        if (sqlite3_step(add) == SQLITE_DONE) result->media++;
        sqlite3_reset(add);
    }
    sqlite3_finalize(add); sqlite3_finalize(json);
    str_free(&s);
}

void *media_read(const char *name, size_t *size)
{
    sqlite3_stmt *s = query("SELECT p.path,m.at,m.packed,m.size,m.method FROM media m JOIN packages p ON p.id=m.package WHERE m.name=?", "s", name);
    Str out = {0};
    if (s && sqlite3_step(s) == SQLITE_ROW) {
        ZipEntry z = {.at = sqlite3_column_int64(s, 1), .packed = sqlite3_column_int64(s, 2), .size = sqlite3_column_int64(s, 3), .method = sqlite3_column_int(s, 4)};
        FILE *f = fopen(text_at(s, 0), "rb");
        if (f) {
            if (z.packed > 24 << 20 || !zip_unpack(f, &z, true, &out, NULL, NULL)) str_free(&out);
            fclose(f);
        }
    }
    sqlite3_finalize(s);
    *size = out.n;
    return out.p;
}

// Anki leaves its database marked for a write-ahead log, which needs shared memory. The package never holds such a log,
// so our temporary copy can be marked as an ordinary one (bytes 18 and 19 of the file).
static void ordinary_journal(const char *path)
{
    FILE *f = fopen(path, "r+b");
    if (!f) return;
    if (!fseek(f, 18, SEEK_SET)) fwrite("\1\1", 1, 2, f);
    fclose(f);
}

static bool import_package(const char *path, const char *temporary, int64_t now)
{
    Zip zip;
    if (!zip_open(&zip, path)) return fail("This is not an Anki package, or the file is damaged.");
    ZipEntry *e = zip_find(&zip, "collection.anki21b");
    if (!e) e = zip_find(&zip, "collection.anki21");
    if (!e) e = zip_find(&zip, "collection.anki2");
    sqlite3 *source = NULL;
    Map decks = {0}, types = {0}, notes = {0};
    bool ok = false;
    if (!e) fail("There are no cards in this package.");
    else if (!zip_unpack(zip.file, e, true, NULL, temporary, show)) fail("Could not unpack it: the file is damaged or the SD card is full.");
    else if (ordinary_journal(temporary), sqlite3_open_v2(temporary, &source, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK || !one(source, "SELECT count(*) FROM col")) fail("Could not read the cards in this package.");
    else {
        unicase(source);
        sqlite3_exec(source, "PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=OFF; PRAGMA cache_size=-1500", NULL, NULL, NULL);
        bool modern = one(source, "SELECT count(*) FROM sqlite_master WHERE name='notetypes'") > 0;
        run("BEGIN");
        take_decks(source, modern, &decks);
        take_notetypes(source, modern, &types);
        ok = take_notes(source, &types, &notes) && take_cards(source, &decks, &notes, now);
        if (ok) take_media(&zip, path);
        if (show) show("Saving", 1, 1);
        if (!ok) { failed(); fail(store_error()); run("ROLLBACK"); }
        else if (!run("COMMIT")) { ok = fail(store_error()); sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL); }
    }
    if (source) sqlite3_close(source);
    remove(temporary);
    free(decks.p); free(types.p); free(notes.p);
    zip_close(&zip);
    return ok;
}

// ---- text files ----
static void escape(Str *out, const char *text, size_t n, bool html)
{
    for (size_t i = 0; i < n; i++) {
        if (text[i] == 31) continue;
        if (html) str_putc(out, text[i]);
        else if (text[i] == '<') str_puts(out, "&lt;");
        else if (text[i] == '>') str_puts(out, "&gt;");
        else if (text[i] == '&') str_puts(out, "&amp;");
        else if (text[i] == '\n') str_puts(out, "<br>");
        else str_putc(out, text[i]);
    }
}
static const char *text_field(const char *p, char separator, Str *out)
{
    out->n = 0;
    str_add(out, "", 0);
    if (*p == '"') {
        for (p++; *p; p++) {
            if (*p == '"' && p[1] != '"') { p++; break; }
            if (*p == '"') p++;
            str_putc(out, *p);
        }
    }
    while (*p && *p != separator && *p != '\n') { if (*p != '\r') str_putc(out, *p); p++; }
    return p;
}
static bool import_text(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return fail("Could not open the file.");
    Str all = {0}, field = {0};
    char block[4096];
    for (size_t n; (n = fread(block, 1, sizeof block, f)) && all.n < 8 << 20; ) str_add(&all, block, n);
    fclose(f);
    const char *p = all.p ? all.p : "", *slash = strrchr(path, '/');
    if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    char deck_name[256], separator = 0;
    snprintf(deck_name, sizeof deck_name, "%s", slash ? slash + 1 : path);
    char *dot = strrchr(deck_name, '.');
    if (dot) *dot = 0;
    bool html = false;
    while (*p == '#') { // the header lines Anki writes
        size_t n = strcspn(p, "\r\n");
        if (!strncmp(p, "#separator:", 11)) {
            const char *v = p + 11;
            separator = !sqlite3_strnicmp(v, "tab", 3) ? '\t' : !sqlite3_strnicmp(v, "comma", 5) ? ',' : !sqlite3_strnicmp(v, "semicolon", 9) ? ';'
                : !sqlite3_strnicmp(v, "pipe", 4) ? '|' : !sqlite3_strnicmp(v, "colon", 5) ? ':' : !sqlite3_strnicmp(v, "space", 5) ? ' ' : *v;
        }
        if (!strncmp(p, "#html:true", 10)) html = true;
        if (!strncmp(p, "#deck:", 6)) snprintf(deck_name, sizeof deck_name, "%.*s", (int)n - 6, p + 6);
        p += n;
        while (*p == '\r' || *p == '\n') p++;
    }
    if (!separator) {
        size_t line = strcspn(p, "\n");
        separator = memchr(p, '\t', line) ? '\t' : memchr(p, ';', line) ? ';' : ',';
    }
    run("BEGIN");
    int64_t deck = deck_make(deck_name), due = number("SELECT coalesce(max(due),0) FROM cards WHERE state=0", "");
    bool ok = deck != 0;
    int total = (int)all.n;
    while (ok && *p) {
        if (show && (result->notes + result->updated) % 50 == 0) show("Cards", (int)(p - all.p), total);
        Str fields = {0}, front = {0};
        int count = 0;
        for (;; p++) {
            p = text_field(p, separator, &field);
            if (count < 2) {
                if (count) str_putc(&fields, 31);
                escape(&fields, field.p, field.n, html);
                if (!count) str_add(&front, field.p, field.n);
            }
            count++;
            if (*p != separator) break;
        }
        if (*p == '\n') p++;
        if (count < 2 || !front.n) result->skipped += front.n > 0;
        else {
            // The same question in the same deck is the same note.
            uint64_t h = 14695981039346656037u;
            for (const char *q = deck_name; *q; q++) h = (h ^ (uint8_t)*q) * 1099511628211u;
            h = (h ^ 31) * 1099511628211u;
            for (size_t i = 0; i < front.n; i++) h = (h ^ (uint8_t)front.p[i]) * 1099511628211u;
            char guid[32];
            snprintf(guid, sizeof guid, "text-%08lx%08lx", (unsigned long)(h >> 32), (unsigned long)(h & 0xFFFFFFFF));
            int64_t note = number("SELECT id FROM notes WHERE guid=?", "s", guid);
            if (note) { ok = finish(query("UPDATE notes SET fields=? WHERE id=?", "si", fields.p, note)); result->updated++; }
            else {
                ok = finish(query("INSERT INTO notes(guid,notetype,tags,fields) VALUES(?,1,'',?)", "ss", guid, fields.p))
                    && finish(query("INSERT INTO cards(note,deck,ord,due) VALUES(last_insert_rowid(),?,0,?)", "ii", deck, ++due));
                result->notes++; result->cards++;
            }
        }
        str_free(&fields); str_free(&front);
    }
    str_free(&all); str_free(&field);
    if (ok && !result->notes && !result->updated) ok = fail("No cards found. Each line needs a question, a tab, and an answer.");
    else if (!ok) fail(store_error());
    if (ok && !run("COMMIT")) ok = fail(store_error());
    if (!ok) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    return ok;
}

bool import_file(const char *path, const char *temporary, int64_t now, ImportResult *out, Progress progress)
{
    memset(out, 0, sizeof *out);
    result = out; show = progress;
    const char *dot = strrchr(path, '.');
    if (dot && (!sqlite3_stricmp(dot, ".txt") || !sqlite3_stricmp(dot, ".csv") || !sqlite3_stricmp(dot, ".tsv"))) return import_text(path);
    return import_package(path, temporary, now);
}
