// The console without its screens, for check_export.py: console DATABASE NOW import FILE | study DECK LIMIT | export FILE DECK | edit GUID TEXT | add DECK
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/core.h"
int main(int argc, char **v)
{
    if (argc < 5 || !store_open(v[1])) return 2;
    int64_t now = atoll(v[2]), deck = 0;
    char temporary[600];
    snprintf(temporary, sizeof temporary, "%s.tmp", v[1]);
    if (!strcmp(v[3], "import")) {
        ImportResult r;
        bool ok = import_file(v[4], temporary, now, &r, NULL);
        printf("{\"cards\":%d,\"updated\":%d,\"progress\":%d}\n", r.cards, r.updated, r.progress);
        return !ok;
    }
    if (!strcmp(v[3], "study")) {
        Study s = {0}; Card c, o[4]; Schedule sch = {.9, {60, 600}, 600, 36500, true};
        study_begin(&s, number("SELECT id FROM decks WHERE name=?", "s", v[4]), now);
        for (int i = 0; i < atoi(v[5]) && study_next(&s, now, &c); i++, now += 7) {
            int rating = 1 + (i * 5 + 3) % 4;
            schedule(&sch, &c, now, o);
            if (!study_answer(&s, &c, &o[rating - 1], rating, now, 4)) return 1;
        }
        study_end(&s);
    }
    if (!strcmp(v[3], "add")) return !note_add(deck_make(v[4]), "from the console", "\xD9\x85\xD8\xAF\xD8\xB1\xD8\xB3\xD8\xA9", true);
    if (!strcmp(v[3], "edit")) return !finish(query("UPDATE notes SET fields=?||char(31)||'new',changed=?2 WHERE id=(SELECT min(id) FROM notes WHERE fields LIKE ?3)", "sis", v[5], now, v[4]));
    if (!strcmp(v[3], "export")) {
        ExportResult r;
        if (*v[5]) deck = number("SELECT id FROM decks WHERE name=?", "s", v[5]);
        bool ok = export_file(v[4], temporary, deck, now, &r, NULL);
        printf("{\"cards\":%d,\"answers\":%d,\"message\":\"%s\"}\n", r.cards, r.answers, r.message);
        return !ok;
    }
    store_close();
    return 0;
}
