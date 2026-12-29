// Anki's template language: {{Field}}, {{filter:Field}}, {{#Field}}...{{/Field}}, {{^Field}}...{{/Field}}, cloze deletions.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"

typedef struct { char **names, **values; int fields, ord; bool cloze, answer; const char *front; } Context;

static const char *value_of(const Context *c, const char *name, size_t n)
{
    for (int i = 0; i < c->fields; i++) if (strlen(c->names[i]) == n && !memcmp(c->names[i], name, n)) return c->values[i];
    return NULL;
}

static bool blank(const char *html) // nothing to see: only spaces, breaks and empty tags
{
    for (const char *p = html; *p; ) {
        if (*p == '<') {
            if (!sqlite3_strnicmp(p, "<img", 4)) return false;
            while (*p && *p != '>') p++;
            if (*p) p++;
        } else if (!strncmp(p, "&nbsp;", 6)) p += 6;
        else if (isspace((unsigned char)*p)) p++;
        else return false;
    }
    return true;
}

static bool cloze_number(const char *p, int *number) // {{c1::
{
    if (strncmp(p, "{{c", 3) || !isdigit((unsigned char)p[3])) return false;
    char *end;
    *number = (int)strtol(p + 3, &end, 10);
    return end[0] == ':' && end[1] == ':';
}
static bool has_cloze(const char *text, int wanted)
{
    int n;
    for (const char *p = text; (p = strstr(p, "{{c")); p += 3) if (cloze_number(p, &n) && n == wanted) return true;
    return false;
}

static const char *cloze(Str *out, const char *p, int wanted, bool answer, bool inside, bool only)
{
    // Reads until the end, or until the }} that closes the deletion we are inside of.
    while (*p) {
        int n;
        if (inside && !strncmp(p, "}}", 2)) return p;
        if (!cloze_number(p, &n)) { str_putc(out, *p++); continue; }
        p = strstr(p, "::") + 2;
        Str body = {0};
        str_add(&body, "", 0);
        p = cloze(&body, p, wanted, answer, true, only);
        if (*p) p += 2;
        char *hint = NULL;
        for (char *q = body.p; (q = strstr(q, "::")); q += 2) hint = q; // the last one, as a class name in a tag may hold ::
        if (hint) { *hint = 0; hint += 2; }
        if (n != wanted) str_puts(out, body.p);
        else {
            str_puts(out, "<span class=cloze>");
            if (answer) str_puts(out, body.p);
            else { str_putc(out, '['); str_puts(out, hint && *hint ? hint : "..."); str_putc(out, ']'); }
            str_puts(out, "</span>");
        }
        str_free(&body);
    }
    return p;
}

enum { RUBY_BOTH, RUBY_BASE, RUBY_READING };
static void furigana(Str *out, const char *text, int kind) // " word[reading]"
{
    for (const char *p = text; *p; ) {
        const char *open = strchr(p, '['), *close = open ? strchr(open, ']') : NULL;
        if (!close) { str_puts(out, p); return; }
        if (!strncmp(open, "[sound:", 7)) { str_add(out, p, close + 1 - p); p = close + 1; continue; }
        const char *word = open;
        while (word > p && word[-1] != ' ' && word[-1] != '>') word--;
        size_t before = word - p;
        if (before && word[-1] == ' ') before--;
        str_add(out, p, before);
        if (kind != RUBY_READING) str_add(out, word, open - word);
        if (kind == RUBY_BOTH) str_puts(out, "<small>(");
        if (kind != RUBY_BASE) str_add(out, open + 1, close - open - 1);
        if (kind == RUBY_BOTH) str_puts(out, ")</small>");
        p = close + 1;
    }
}

static void strip_tags(Str *out, const char *html)
{
    for (const char *p = html; *p; p++) {
        if (*p == '<') { while (*p && *p != '>') p++; if (!*p) return; }
        else str_putc(out, *p);
    }
}

static void put_field(const Context *c, Str *out, const char *tag, size_t n)
{
    const char *name = tag;
    for (const char *p = tag; p < tag + n; p++) if (*p == ':') name = p + 1;
    size_t length = tag + n - name;
    if (length == 9 && !memcmp(name, "FrontSide", 9)) { if (c->front) str_puts(out, c->front); return; }
    const char *value = value_of(c, name, length);
    if (!value) {
        name = tag; length = n; // a field with a colon in its name
        value = value_of(c, tag, n);
        if (!value) return; // Tags, Deck and the like, or a mistake in the template
    }
    Str now = {0};
    str_puts(&now, value);
    while (name > tag) { // filters apply from the field outwards
        const char *end = name - 1, *f = end;
        while (f > tag && f[-1] != ':') f--;
        while (f < end && isspace((unsigned char)*f)) f++;
        size_t k = end - f;
        Str next = {0};
        str_add(&next, "", 0);
#define IS(word) (k == sizeof word - 1 && !memcmp(f, word, k))
        if (IS("cloze")) cloze(&next, now.p, c->ord + 1, c->answer, false, false);
        else if (IS("furigana")) furigana(&next, now.p, RUBY_BOTH);
        else if (IS("kanji")) furigana(&next, now.p, RUBY_BASE);
        else if (IS("kana")) furigana(&next, now.p, RUBY_READING);
        else if (IS("text")) strip_tags(&next, now.p);
        else if (IS("type")) { if (c->answer) str_puts(&next, now.p); }
        else if (IS("hint")) {
            if (c->answer || blank(now.p)) str_puts(&next, now.p);
            else { str_puts(&next, "<small><i>("); str_add(&next, name, length); str_puts(&next, ")</i></small>"); }
        } else { str_free(&next); next = now; now = (Str){0}; }
        str_free(&now);
        now = next;
        name = f;
        while (name > tag && name[-1] != ':') name--;
    }
    if (now.p) str_puts(out, now.p);
    str_free(&now);
}

static const char *render(const Context *c, Str *out, const char *p, const char *until, size_t until_length, bool visible)
{
    while (*p) {
        const char *open = strstr(p, "{{"), *close = open ? strstr(open, "}}") : NULL;
        if (!close) { if (visible) str_puts(out, p); return p + strlen(p); }
        if (visible) str_add(out, p, open - p);
        p = close + 2;
        const char *tag = open + 2;
        if (*tag == '{') { tag++; if (*p == '}') p++; }
        while (tag < close && isspace((unsigned char)*tag)) tag++;
        size_t n = close - tag;
        while (n && isspace((unsigned char)tag[n - 1])) n--;
        char kind = n ? *tag : 0;
        if (kind == '#' || kind == '^' || kind == '/') {
            tag++; n--;
            while (n && isspace((unsigned char)*tag)) { tag++; n--; }
            if (kind == '/') { if (until && n == until_length && !memcmp(tag, until, n)) return p; continue; }
            const char *value = value_of(c, tag, n);
            bool full = value && !blank(value);
            if (!value && c->cloze && n > 1 && tag[0] == 'c') full = atoi(tag + 1) == c->ord + 1;
            p = render(c, out, p, tag, n, visible && full == (kind == '#'));
        } else if (visible && n && kind != '!') put_field(c, out, tag, n);
    }
    return p;
}

char *render_template(const char *format, char **names, char **values, int fields, int ord, bool is_cloze, bool answer, const char *front)
{
    Context c = {names, values, fields, ord, is_cloze, answer, front};
    Str out = {0};
    str_add(&out, "", 0);
    render(&c, &out, format, NULL, 0, true);
    return out.p;
}

bool card_text(int64_t card, CardText *out)
{
    memset(out, 0, sizeof *out);
    sqlite3_stmt *s = query("SELECT c.note, c.ord, y.cloze, y.css, t.question, t.answer FROM cards c JOIN notes n ON n.id=c.note JOIN notetypes y ON y.id=n.notetype"
        " LEFT JOIN templates t ON t.notetype=y.id AND t.ord=CASE WHEN y.cloze THEN 0 ELSE c.ord END WHERE c.id=?", "i", card);
    bool ok = s && sqlite3_step(s) == SQLITE_ROW;
    if (ok) {
        char **names, **values;
        const char *q = (const char *)sqlite3_column_text(s, 4), *a = (const char *)sqlite3_column_text(s, 5), *css = (const char *)sqlite3_column_text(s, 3);
        int fields = note_fields(sqlite3_column_int64(s, 0), &names, &values), ord = sqlite3_column_int(s, 1);
        bool is_cloze = sqlite3_column_int(s, 2);
        out->css = strdup(css ? css : "");
        out->question = render_template(q ? q : "", names, values, fields, ord, is_cloze, false, NULL);
        // The question's sounds were heard already; they do not play again with the answer.
        Str front = {0};
        str_add(&front, "", 0);
        for (const char *p = out->question ? out->question : ""; *p; ) {
            const char *end = !strncmp(p, "[sound:", 7) ? strchr(p, ']') : NULL;
            if (end) p = end + 1; else str_putc(&front, *p++);
        }
        if (is_cloze) { // its question side has the gap; Anki shows the answer template alone
            bool any = false;
            for (int i = 0; i < fields; i++) any |= has_cloze(values[i], ord + 1);
            if (!any) { free(out->question); out->question = strdup("<i>This deletion was removed from the note.</i>"); }
        }
        out->answer = render_template(a ? a : "", names, values, fields, ord, is_cloze, true, front.p);
        str_free(&front);
        fields_free(names, values, fields);
    }
    sqlite3_finalize(s);
    return ok && out->question && out->answer;
}
void card_text_free(CardText *t) { free(t->question); free(t->answer); free(t->css); memset(t, 0, sizeof *t); }
