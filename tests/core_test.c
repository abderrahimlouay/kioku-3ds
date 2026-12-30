// core_test DECKS_FOLDER WORK_FOLDER: imports the packages of make_decks.py and studies them.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/core.h"
static int checks, wrong;
#define CHECK(c) do { checks++; if (!(c)) { wrong++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static void same(const char *got, const char *want, int line) { checks++; if (strcmp(got, want)) { wrong++; printf("line %d:\n got  %s\n want %s\n", line, got, want); } }
#define SAME(a, b) same(a, b, __LINE__)
static void show(const char *html, const char *css, Str *o)
{
    Page g; html_parse(html, css, &g); o->n = 0; str_add(o, "", 0);
    for (int i = 0; i < g.count; i++) {
        Run *r = &g.runs[i]; char b[80];
        if (r->kind == RUN_TEXT) {
            snprintf(b, sizeof b, "{%s%s%s%s", r->bold ? "b" : "", r->italic ? "i" : "", r->underline ? "u" : "", r->script > 0 ? "^" : r->script < 0 ? "_" : ""); str_puts(o, b);
            if (r->color != NO_COLOR) { snprintf(b, sizeof b, "#%06x", (unsigned)r->color); str_puts(o, b); }
            if (fabsf(r->size - 1) > .01f) { snprintf(b, sizeof b, "*%.2f", r->size); str_puts(o, b); }
            if (r->align) str_puts(o, r->align == ALIGN_LEFT ? "<" : ">");
            str_puts(o, "|"); str_puts(o, r->text); str_puts(o, "}");
        } else { str_puts(o, r->kind == RUN_BREAK ? "/" : r->kind == RUN_IMAGE ? "[img " : r->kind == RUN_RULE ? "--" : r->kind == RUN_ANSWER ? "==" : "[snd "); if (*r->text) { str_puts(o, r->text); str_puts(o, "]"); } }
    }
    page_free(&g);
}
#define HTML(h, css, want) do { show(h, css, &o); SAME(o.p, want); } while (0)
static void text_tests(void)
{
    Str o = {0};
    HTML("a <b>bold</b>  and\n<i>it</i>", "", "{|a}{b| bold}{| and}{i| it}");
    HTML("one<br>two<br><br>three<div>four</div>five", "", "{|one}/{|two}//{|three}/{|four}/{|five}");
    HTML("x &lt; y &amp; z&nbsp;&#233;&#x4E00; AT&T", "", "{|x < y & z\xC2\xA0\xC3\xA9\xE4\xB8\x80 AT&T}");
    HTML("<ul><li>a<li>b</ul><ol><li>c</li><li>d</li></ol>", "", "{<|\xE2\x80\xA2 a}/{<|\xE2\x80\xA2 b}/{<|1. c}/{<|2. d}/");
    HTML("H<sub>2</sub>O <span style=\"color: #f00; font-size:30px\">r</span><font color=blue>b</font>", "", "{|H}{_|2}{|O}{#ff0000*1.50| r}{#0000ff|b}");
    HTML("<img src=\"a%20b.jpg\"><hr id=answer>q[sound:x.mp3]", "", "[img a b.jpg]=={|q}[snd x.mp3]");
    HTML("<div class='x y'>k</div><p id=z>l</p><script>var a='<b>';</script>m<style>.q{}</style>", ".card{text-align:left;color:black} .card .y{color:rgb(1, 2,3);font-weight:bold} #z{display:none} .nightMode .y{color:red} @media x{.y{color:red}}", "{b#010203<|k}/{<|m}");
    HTML("a < b <unclosed", "", "{|a < b}");
    HTML("<b><i>x</b>y</i>", "", "{bi|x}{|y}");
    HTML("\\(x^2\\) [latex]\\pi[/latex]", "", "{|x^2 \\pi}");
    char *names[] = {"Front", "Back", "Text", "None"}, *values[] = {"<b>f</b>", " \xE6\xBC\xA2\xE5\xAD\x97[\xE3\x81\x8B] a", "A {{c1::one::hint}} {{c2::two}} {{c1::x {{c2::y}} z}}", "<br>"};
#define T(f, ord, ans, want) do { char *r = render_template(f, names, values, 4, ord, true, ans, "FRONT"); SAME(r, want); free(r); } while (0)
    T("{{Front}}-{{ text:Front }}-{{Missing}}-{{FrontSide}}", 0, true, "<b>f</b>-f--FRONT");
    T("{{#Front}}y{{^None}}n{{/None}}{{/Front}}{{#None}}z{{/None}}{{#c2}}two{{/c2}}{{#c1}}one{{/c1}}", 0, false, "ynone");
    T("{{cloze:Text}}", 0, false, "A <span class=cloze>[hint]</span> two <span class=cloze>[...]</span>");
    T("{{cloze:Text}}", 0, true, "A <span class=cloze>one</span> two <span class=cloze>x y z</span>");
    T("{{cloze:Text}}", 1, false, "A one <span class=cloze>[...]</span> x <span class=cloze>[...]</span> z");
    T("{{furigana:Back}}|{{kana:Back}}|{{kanji:Back}}", 0, false, "\xE6\xBC\xA2\xE5\xAD\x97<small>(\xE3\x81\x8B)</small> a|\xE3\x81\x8B a|\xE6\xBC\xA2\xE5\xAD\x97 a");
    T("{{type:Front}}", 0, false, ""); T("{{type:Front}}", 0, true, "<b>f</b>");
    T("{{broken", 0, false, "{{broken"); T("{{#Front}}open", 0, false, "open");
    str_free(&o);
}
static int64_t now = 1800000000;
static char work[500], decks[500], path[1100], temporary[600];
static ImportResult r;
static bool take(const char *name) { snprintf(path, sizeof path, "%s/%s", decks, name); bool ok = import_file(path, temporary, now, &r, NULL); printf("%s: %d notes, %d updated, %d cards, %d media, %d skipped %s [%s]\n", name, r.notes, r.updated, r.cards, r.media, r.skipped, r.message, store_error()); return ok; }
static Deck *find(Deck *d, int n, const char *name) { for (int i = 0; i < n; i++) if (!strcmp(d[i].name, name)) return &d[i]; return NULL; }
static void open_new(const char *name) { char p[600]; snprintf(p, sizeof p, "%s/%s", work, name); remove(p); CHECK(store_open(p)); }
static void media_test(void)
{
    static const struct { const char *name, *start; int n; } M[] = {{"sun.jpg", "\xFF\xD8", 2}, {"sun.png", "\x89PNG", 4}, {"beep.ogg", "OggS", 4}};
    for (int i = 0; i < 3; i++) { size_t n; char *p = media_read(M[i].name, &n); CHECK(p && n > 1000 && !memcmp(p, M[i].start, M[i].n)); free(p); }
    size_t n; CHECK(!media_read("nothing.jpg", &n));
}
int main(int argc, char **argv)
{
    (void)argc;
    setvbuf(stdout, NULL, _IONBF, 0);
    snprintf(decks, sizeof decks, "%s", argv[1]); snprintf(work, sizeof work, "%s", argv[2]); snprintf(temporary, sizeof temporary, "%s/import.tmp", work);
    text_tests();
    const char *names[] = {"new.apkg", "legacy.apkg"};
    for (int k = 0; k < 2; k++) {
        open_new("a.db"); CHECK(take(names[k])); CHECK(r.notes == 49 && r.cards == 51 && r.media == 4 && !r.skipped); media_test();
        Deck *d; int n = decks_load(&d, now);
        CHECK(n == 7); SAME(d[0].name, "Demo"); CHECK(d[0].cards == 51 && d[0].fresh == 20 && d[0].parent);
        int64_t french = find(d, n, "Demo::French")->id, science = find(d, n, "Demo::Science")->id, demo = d[0].id; decks_free(d, n);
        CHECK(take(names[k])); CHECK(!r.notes && !r.cards && r.updated == 49);
        Study s = {0}; Card c, o[4]; CardText t; Schedule sch = {.9, {60, 600}, 600, 36500, true};
        study_begin(&s, french, now); CHECK(s.count == 2); CHECK(study_next(&s, now, &c)); CHECK(card_text(c.id, &t));
        SAME(t.question, "la <b>pomme</b>"); SAME(t.answer, "la <b>pomme</b>\n\n<hr id=answer>\n\nthe apple<br><i>une pomme rouge</i>"); card_text_free(&t);
        int64_t first = c.id; schedule(&sch, &c, now, o); char b[4][16]; for (int i = 0; i < 4; i++) interval_text(&o[i], now, b[i], 16);
        printf("buttons: %s | %s | %s | %s\n", b[0], b[1], b[2], b[3]); SAME(b[0], "1 min"); SAME(b[2], "10 min");
        CHECK(study_answer(&s, &c, &o[3], EASY, now, 5)); CHECK(study_next(&s, now, &c)); CHECK(c.id != first); CHECK(card_text(c.id, &t)); SAME(t.question, "bonjour"); card_text_free(&t);
        int f, l, q; study_counts(&s, now, &f, &l, &q); CHECK(f == 1 && l == 0 && q == 0);
        schedule(&sch, &c, now, o); CHECK(study_answer(&s, &c, &o[2], GOOD, now, 5)); study_counts(&s, now, &f, &l, &q); CHECK(f == 0 && l == 1);
        CHECK(study_next(&s, now, &c) && c.state == LEARNING && c.step == 1); // ahead of time, nothing else left
        CHECK(study_undo(&s) == c.id); study_counts(&s, now, &f, &l, &q); CHECK(f == 1 && l == 0); CHECK(study_next(&s, now, &c) && c.state == NEW);
        CHECK(study_undo(&s) == first); CHECK(!study_undo(&s)); CHECK(number("SELECT count(*) FROM answers", "") == 0); CHECK(number("SELECT count(*) FROM cards WHERE buried", "") == 0);
        // The reversed card waits: its sibling was shown today.
        study_begin(&s, science, now); CHECK(s.count == 3); CHECK(study_next(&s, now, &c)); CHECK(card_text(c.id, &t)); Str w = {0}; show(t.question, t.css, &w); SAME(w.p, "{|Water is}{b#0000ff| [...]}{| and boils at 100 \xC2\xB0" "C.}"); show(t.answer, t.css, &w); str_free(&w); card_text_free(&t);
        // A month of study: limits, order, and nothing lost.
        int64_t day = now; int most = 0;
        for (int i = 0; i < 40; i++, day += DAY) {
            int answered = 0, fresh = 0; int64_t clock = day; study_begin(&s, demo, clock);
            while (study_next(&s, clock, &c) && answered < 500) {
                if (c.state == NEW) fresh++;
                schedule(&sch, &c, clock, o); for (int j = 0; j < 4; j++) { CHECK(o[j].due > clock); if (j) CHECK(o[j].due >= o[j - 1].due); }
                int g = (answered * 7 + i) % 9 == 0 ? AGAIN : (answered + i) % 5 == 0 ? HARD : GOOD; CHECK(study_answer(&s, &c, &o[g - 1], g, clock, 3)); answered++; clock += 20;
            }
            CHECK(fresh <= 20); CHECK(answered < 500); if (answered > most) most = answered;
        }
        CHECK(number("SELECT count(*) FROM cards WHERE state=0", "") == 0); Stats st; stats_load(&st, day - DAY); CHECK(st.total == 51); printf("most in a day %d, streak %d, mature %d, right %d/%d\n", most, st.streak, st.mature, st.right, st.answered);
        CHECK(!deck_rename(demo, "Demo::Inside")); CHECK(deck_rename(demo, "Other::Place")); n = decks_load(&d, now); CHECK(n == 8 && find(d, n, "Other::Place::French")); decks_free(d, n);
        deck_delete(demo); n = decks_load(&d, now); CHECK(n == 1); decks_free(d, n); CHECK(!number("SELECT count(*) FROM notes", "") && !number("SELECT count(*) FROM cards", "") && !number("SELECT count(*) FROM answers", ""));
        study_end(&s); store_close();
    }
    // Undo gives back a learned card exactly as it was, and an answer list of version 0.1 is repaired.
    open_new("u.db"); { int64_t d = deck_make("U"), n0 = note_add(d, "a", "b", false); (void)n0; Schedule sch = {.9, {60, 600}, 600, 36500, true}; Card c, o[4], back; Study s = {0}; int64_t clock = now;
        for (int i = 0; i < 6; i++) { study_begin(&s, d, clock); CHECK(study_next(&s, clock, &c)); schedule(&sch, &c, clock, o);
            CHECK(study_answer(&s, &c, &o[i == 3 ? AGAIN - 1 : EASY - 1], i == 3 ? AGAIN : EASY, clock, 3)); CHECK(study_undo(&s) == c.id); CHECK(card_load(c.id, &back)); CHECK(!memcmp(&back, &c, sizeof c));
            study_begin(&s, d, clock); CHECK(study_answer(&s, &c, &o[i == 3 ? AGAIN - 1 : EASY - 1], i == 3 ? AGAIN : EASY, clock, 3)); card_load(c.id, &back); clock = back.due + 60; }
        study_end(&s); card_load(c.id, &back); CHECK(back.lapses == 1);
        run("CREATE TEMP TABLE good AS SELECT * FROM answers"); sqlite3_stmt *q = query("SELECT id,last,difficulty FROM answers", "");
        while (sqlite3_step(q) == SQLITE_ROW) { int64_t bits; double x = sqlite3_column_double(q, 2); memcpy(&bits, &x, 8); finish(query("UPDATE answers SET last=0,difficulty=?,lapses=NULL WHERE id=?", "ii", bits, sqlite3_column_int64(q, 0))); }
        sqlite3_finalize(q); int64_t bits; memcpy(&bits, &back.difficulty, 8); finish(query("UPDATE cards SET last=0,difficulty=?", "i", bits));
        run("CREATE TABLE keep AS SELECT * FROM good"); store_close(); char p[600]; snprintf(p, sizeof p, "%s/u.db", work); CHECK(store_open(p));
        CHECK(number("SELECT count(*) FROM answers a JOIN keep k USING(id) WHERE a.last=k.last AND abs(a.difficulty-k.difficulty)<1e-9 AND a.lapses=k.lapses AND a.stability=k.stability", "") == 6);
        CHECK(card_load(c.id, &c)); CHECK(c.last == number("SELECT max(time) FROM answers", "") && fabs(c.difficulty - back.difficulty) < 1e-9);
        // The same for a card whose first answers were given elsewhere.
        run("DELETE FROM answers WHERE id=(SELECT min(id) FROM answers); UPDATE answers SET last=0,lapses=NULL");
        store_close(); CHECK(store_open(p));
        CHECK(number("SELECT count(*) FROM answers a JOIN keep k USING(id) WHERE a.last=k.last AND a.lapses=k.lapses", "") == 4); // the first one can only be guessed
        CHECK(!finish(query("UPDATE cards SET due=? WHERE id=?", "i", now))); store_close(); }
    open_new("p.db"); FILE *crt = fopen("/dev/null", "r"); fclose(crt);
    now = atoll(argv[3]); CHECK(take("progress.apkg")); CHECK(number("SELECT count(*) FROM cards WHERE state=2", "") == 4 && number("SELECT count(*) FROM cards WHERE state=1", "") == 4);
    CHECK(number("SELECT count(*) FROM cards WHERE state=2 AND stability BETWEEN 3 AND 5 AND due>? AND due<=?", "ii", now + 2 * DAY, now + 6 * DAY) == 4); store_close();
    open_new("big.db"); CHECK(take("big.apkg")); CHECK(r.cards == 10000); store_close();
    // text
    open_new("t.db"); char p[600]; snprintf(p, sizeof p, "%s/My words.txt", work); FILE *f = fopen(p, "wb"); fputs("\xEF\xBB\xBFone & two\tun\r\n\"a \"\"q\"\"\nline\"\tb\textra\nno answer\n\nlast\tz", f); fclose(f);
    CHECK(import_file(p, temporary, now, &r, NULL)); CHECK(r.notes == 3 && r.skipped == 1); CHECK(number("SELECT count(*) FROM notes WHERE fields='a \"q\"<br>line'||char(31)||'b'", "") == 1); CHECK(number("SELECT count(*) FROM notes WHERE fields='one &amp; two'||char(31)||'un'", "") == 1);
    CHECK(import_file(p, temporary, now, &r, NULL) && r.updated == 3 && !r.notes); CHECK(number("SELECT count(*) FROM decks WHERE name='My words'", "") == 1);
    int64_t deck = deck_make("My words"), note = note_add(deck, "f", "b", true); CHECK(note); note_set_field(note, 1, "new"); CHECK(number("SELECT count(*) FROM notes WHERE id=? AND fields='f'||char(31)||'new'", "i", note) == 1); CHECK(number("SELECT count(*) FROM cards", "") == 5); note_delete(note); CHECK(number("SELECT count(*) FROM cards", "") == 3);
    // damaged packages must not crash or leave anything behind
    snprintf(path, sizeof path, "%s/new.apkg", decks); f = fopen(path, "rb"); static uint8_t data[200000]; size_t size = fread(data, 1, sizeof data, f); fclose(f); snprintf(p, sizeof p, "%s/bad.apkg", work); int fine = 0;
    for (int i = 0; i < 300; i++) { static uint8_t bad[200000]; memcpy(bad, data, size); srand(i); size_t n = i % 3 ? size : (size_t)rand() % size; for (int j = 0; j < 1 + i % 20; j++) bad[i % 2 ? (size_t)rand() % size : size - 1 - (size_t)rand() % 700] = rand(); f = fopen(p, "wb"); fwrite(bad, 1, n, f); fclose(f); fine += import_file(p, temporary, now, &r, NULL); CHECK(sqlite3_get_autocommit(db)); }
    printf("damaged packages: %d of 300 still importable\n", fine); store_close();
    printf("%d checks, %d wrong\n", checks, wrong); return wrong != 0;
}
