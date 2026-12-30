// Writes decks as an Anki package (the old format, which every version reads). Pictures and sounds are not in it: Anki has them already.
// All times are the console's local time; the Anki add-on in anki-addon turns them into real ones.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "core.h"

#define FROM "1700000000000" // our small numbers become numbers like Anki's own
#define TYPE(id) "CASE WHEN " id "<3 THEN 1767052800000+" id " ELSE " id " END"
#define DAY_OF(t) "((" t "-14400)/86400)"
#define CHOSEN "(SELECT id FROM decks WHERE ?1=0 OR id=?1 OR (name>=(SELECT name||'::' FROM decks WHERE id=?1) AND name<(SELECT name||':;' FROM decks WHERE id=?1)))"
// The interval a card had: days, or seconds below zero while learning.
#define INTERVAL(state, due, last) "CASE " state " WHEN 0 THEN 0 WHEN 2 THEN max(1," DAY_OF(due) "-" DAY_OF(last) ") ELSE -max(1," due "-" last ") END"

static const char SCHEMA[] =
    "CREATE TABLE x.col(id integer primary key,crt integer not null,mod integer not null,scm integer not null,ver integer not null,dty integer not null,usn integer not null,ls integer not null,conf text not null,models text not null,decks text not null,dconf text not null,tags text not null);"
    "CREATE TABLE x.notes(id integer primary key,guid text not null,mid integer not null,mod integer not null,usn integer not null,tags text not null,flds text not null,sfld integer not null,csum integer not null,flags integer not null,data text not null);"
    "CREATE TABLE x.cards(id integer primary key,nid integer not null,did integer not null,ord integer not null,mod integer not null,usn integer not null,type integer not null,queue integer not null,due integer not null,ivl integer not null,factor integer not null,reps integer not null,lapses integer not null,left integer not null,odue integer not null,odid integer not null,flags integer not null,data text not null);"
    "CREATE TABLE x.revlog(id integer primary key,cid integer not null,usn integer not null,ease integer not null,ivl integer not null,lastIvl integer not null,factor integer not null,time integer not null,type integer not null);"
    "CREATE TABLE x.graves(usn integer not null,oid integer not null,type integer not null);";
static const char INDEXES[] =
    "CREATE INDEX x.ix_notes_usn on notes(usn);CREATE INDEX x.ix_cards_usn on cards(usn);CREATE INDEX x.ix_revlog_usn on revlog(usn);"
    "CREATE INDEX x.ix_cards_nid on cards(nid);CREATE INDEX x.ix_cards_sched on cards(did,queue,due);CREATE INDEX x.ix_revlog_cid on revlog(cid);CREATE INDEX x.ix_notes_csum on notes(csum);";

static const char NOTES[] = "INSERT INTO x.notes SELECT " FROM "+id,guid," TYPE("notetype") ",changed,-1,coalesce(tags,''),fields,"
    " substr(fields,1,instr(fields||char(31),char(31))-1),0,0,'' FROM notes WHERE id IN (SELECT note FROM cards WHERE deck IN " CHOSEN ") ORDER BY id";

// ?2 is the first day of the package's calendar
static const char CARDS[] = "INSERT INTO x.cards SELECT " FROM "+id," FROM "+note," FROM "+deck,ord,last,-1,state,"
    " CASE WHEN suspended THEN -1 WHEN state=3 THEN 1 ELSE state END,"
    " CASE state WHEN 0 THEN min(max(due,0),1000000000) WHEN 2 THEN " DAY_OF("due") "-?2 ELSE due END,"
    " CASE state WHEN 2 THEN max(1," DAY_OF("due") "-" DAY_OF("last") ") WHEN 3 THEN max(1,CAST(stability AS INT)) ELSE 0 END,"
    " CASE state WHEN 0 THEN 0 ELSE 2500 END,reps,lapses,CASE state WHEN 1 THEN CASE step WHEN 0 THEN 2002 ELSE 1001 END WHEN 3 THEN 1001 ELSE 0 END,0,0,0,"
    " CASE WHEN state<>0 AND stability>0 THEN json_object('s',round(stability,4),'d',round(difficulty,3),'lrt',last) ELSE '' END"
    " FROM cards WHERE deck IN " CHOSEN " ORDER BY id";

static const char ANSWERS[] = "INSERT OR IGNORE INTO x.revlog SELECT time*1000+id%1000," FROM "+card,-1,rating," INTERVAL("state2", "due2", "last2") "," INTERVAL("state", "due", "last") ","
    " CAST(((difficulty2-1)/9+0.1)*1000 AS INT),seconds*1000,CASE state WHEN 2 THEN 1 WHEN 3 THEN 2 ELSE 0 END FROM ("
    "SELECT a.*, lead(a.state,1,c.state) OVER w state2, lead(a.due,1,c.due) OVER w due2, lead(a.last,1,c.last) OVER w last2, lead(a.difficulty,1,c.difficulty) OVER w difficulty2"
    " FROM answers a JOIN cards c ON c.id=a.card WHERE c.deck IN " CHOSEN " WINDOW w AS (PARTITION BY a.card ORDER BY a.id)) ORDER BY 1";

#define LATEX "'\\documentclass[12pt]{article}'||char(10)||'\\special{papersize=3in,5in}'||char(10)||'\\usepackage[utf8]{inputenc}'||char(10)||'\\usepackage{amssymb,amsmath}'||char(10)||'\\pagestyle{empty}'||char(10)||'\\setlength{\\parindent}{0in}'||char(10)||'\\begin{document}'||char(10)"
static const char COLLECTION[] = "INSERT INTO x.col SELECT 1,?2*86400+43200,?3*1000,?3*1000,11,0,0,0,"
    " json_object('kioku',1,'schedVer',2,'sched2021',json('true'),'curDeck',1,'activeDecks',json('[1]'),'nextPos',1,'collapseTime',1200,'timeLim',0,'estTimes',json('true'),'dueCounts',json('true'),"
    "  'newSpread',0,'curModel',null,'sortType','noteFld','sortBackwards',json('false'),'addToCur',json('true'),'dayLearnFirst',json('false')),"
    " (SELECT json_group_object(CAST(" TYPE("t.id") " AS TEXT),json_object('id'," TYPE("t.id") ",'name',CASE WHEN t.id<3 THEN 'Kioku '||t.name ELSE t.name END,'type',t.cloze,'mod',0,'usn',0,'sortf',0,'did',null,"
    "   'tmpls',json((SELECT json_group_array(json_object('name',name,'ord',ord,'qfmt',question,'afmt',answer,'bqfmt','','bafmt','','did',null,'bfont','','bsize',0)) FROM templates WHERE notetype=t.id)),"
    "   'flds',json((SELECT json_group_array(json_object('name',value,'ord',key,'sticky',json('false'),'rtl',json('false'),'font','Arial','size',20,'media',json('[]')))"
    "     FROM json_each('['||replace(json_quote(t.fields),'\\u001f','\",\"')||']'))),"
    "   'css',CASE WHEN t.id<3 THEN '.card{font-family:arial;font-size:20px;text-align:center;color:black;background-color:white}' ELSE t.css END,'latexPre'," LATEX ",'latexPost','\\end{document}','req',json('[]')))"
    "  FROM notetypes t WHERE id IN (SELECT notetype FROM notes WHERE id IN (SELECT note FROM cards WHERE deck IN " CHOSEN "))),"
    " (SELECT json_group_object(CAST(id AS TEXT),json_object('id',id,'name',name,'mod',0,'usn',0,'desc','','dyn',0,'conf',1,'collapsed',json('false'),'browserCollapsed',json('false'),"
    "   'newToday',json('[0,0]'),'revToday',json('[0,0]'),'lrnToday',json('[0,0]'),'timeToday',json('[0,0]'),'extendNew',0,'extendRev',0))"
    "  FROM (SELECT 1 id,'Default' name UNION ALL SELECT " FROM "+id,name FROM decks WHERE id IN " CHOSEN ")),"
    " '{\"1\":{\"id\":1,\"mod\":0,\"name\":\"Default\",\"usn\":0,\"maxTaken\":60,\"autoplay\":true,\"timer\":0,\"replayq\":true,\"dyn\":false,"
    "\"new\":{\"bury\":true,\"delays\":[1,10],\"initialFactor\":2500,\"ints\":[1,4,7],\"order\":1,\"perDay\":20,\"separate\":true},"
    "\"rev\":{\"bury\":true,\"ease4\":1.3,\"fuzz\":0.05,\"ivlFct\":1,\"maxIvl\":36500,\"minSpace\":1,\"perDay\":200,\"hardFactor\":1.2},"
    "\"lapse\":{\"delays\":[10],\"leechAction\":1,\"leechFails\":8,\"minInt\":1,\"mult\":0}}}','{}'";

// ---- writing the zip ----
static void le(uint8_t *p, uint32_t v, int bytes) { for (int i = 0; i < bytes; i++) p[i] = (uint8_t)(v >> 8 * i); }

// Packs a file (from) or a text (data). The sizes are known only at the end, so the header is written again.
static bool pack(FILE *out, ZipEntry *z, uint32_t *check, const char *from, const char *data, Progress progress)
{
    enum { CHUNK = 0x8000 };
    uint8_t h[30] = {'P', 'K', 3, 4, 20}, *in = malloc(CHUNK), *packed = malloc(CHUNK);
    FILE *f = from ? fopen(from, "rb") : NULL;
    z_stream d = {0};
    bool open = false, ok = in && packed && (f || !from);
    uint32_t total = from ? 0 : (uint32_t)strlen(data);
    if (f && !fseek(f, 0, SEEK_END)) { total = (uint32_t)ftell(f); rewind(f); }
    z->at = (uint32_t)ftell(out);
    z->method = 8; z->size = z->packed = 0;
    *check = crc32(0, NULL, 0);
    h[8] = 8; h[12] = 0x21; // 1 January 1980
    le(h + 26, (uint32_t)strlen(z->name), 2);
    ok = ok && fwrite(h, 1, 30, out) == 30 && fputs(z->name, out) >= 0 && (open = deflateInit2(&d, 4, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK);
    while (ok) {
        size_t n = total - z->size < CHUNK ? total - z->size : CHUNK;
        if (f ? fread(in, 1, n, f) != n : (memcpy(in, data + z->size, n), false)) { ok = false; break; }
        *check = crc32(*check, in, n);
        z->size += n;
        bool last = z->size == total;
        d.next_in = in; d.avail_in = n;
        do {
            d.next_out = packed; d.avail_out = CHUNK;
            deflate(&d, last ? Z_FINISH : Z_NO_FLUSH);
            size_t made = CHUNK - d.avail_out;
            ok = fwrite(packed, 1, made, out) == made;
            z->packed += made;
        } while (ok && d.avail_out == 0);
        if (progress) progress("Packing", z->size, total);
        if (last) break;
    }
    if (open) deflateEnd(&d);
    if (f) fclose(f);
    free(in); free(packed);
    le(h + 14, *check, 4); le(h + 18, z->packed, 4); le(h + 22, z->size, 4);
    return ok && !fseek(out, z->at, SEEK_SET) && fwrite(h, 1, 30, out) == 30 && !fseek(out, 0, SEEK_END);
}

static bool write_package(const char *path, const char *database, Progress progress)
{
    FILE *out = fopen(path, "wb");
    if (!out) return false;
    ZipEntry z[2] = {{.name = "collection.anki2"}, {.name = "media"}};
    uint32_t check[2];
    bool ok = pack(out, &z[0], &check[0], database, NULL, progress) && pack(out, &z[1], &check[1], NULL, "{}", NULL);
    uint32_t at = (uint32_t)ftell(out), size = 0;
    for (int i = 0; ok && i < 2; i++) {
        uint8_t h[46] = {'P', 'K', 1, 2, 20, 0, 20};
        uint32_t name = (uint32_t)strlen(z[i].name);
        h[10] = 8; h[14] = 0x21;
        le(h + 16, check[i], 4); le(h + 20, z[i].packed, 4); le(h + 24, z[i].size, 4); le(h + 28, name, 2); le(h + 42, z[i].at, 4);
        ok = fwrite(h, 1, 46, out) == 46 && fputs(z[i].name, out) >= 0;
        size += 46 + name;
    }
    uint8_t e[22] = {'P', 'K', 5, 6};
    e[8] = e[10] = 2;
    le(e + 12, size, 4); le(e + 16, at, 4);
    ok = ok && fwrite(e, 1, 22, out) == 22;
    return !fclose(out) && ok;
}

bool export_file(const char *path, const char *temporary, int64_t deck, int64_t now, ExportResult *result, Progress progress)
{
    memset(result, 0, sizeof *result);
    remove(temporary);
    int64_t first = day_of(now) - 1; // yesterday; overdue cards get days below zero, which Anki knows
    bool ok = finish(query("ATTACH ? AS x", "s", temporary)) && run("PRAGMA x.journal_mode=OFF; PRAGMA x.synchronous=OFF") && run("BEGIN") && run(SCHEMA);
    if (ok && progress) progress("Notes", 1, 10);
    ok = ok && finish(query(NOTES, "i", deck));
    if (ok && progress) progress("Cards", 4, 10);
    ok = ok && finish(query(CARDS, "ii", deck, first));
    if (ok && progress) progress("Answers", 7, 10);
    ok = ok && finish(query(ANSWERS, "i", deck)) && finish(query(COLLECTION, "iii", deck, first, now));
    if (ok && progress) progress("Saving", 9, 10);
    ok = ok && run(INDEXES);
    if (ok) {
        result->cards = (int)number("SELECT count(*) FROM x.cards", "");
        result->answers = (int)number("SELECT count(*) FROM x.revlog", "");
    }
    ok = ok && run("COMMIT");
    if (!ok) snprintf(result->message, sizeof result->message, "%s", store_error());
    if (!sqlite3_get_autocommit(db)) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    sqlite3_exec(db, "DETACH x", NULL, NULL, NULL);
    if (ok && !result->cards) { ok = false; snprintf(result->message, sizeof result->message, "There are no cards to export."); }
    else if (ok) {
        // The old file goes only once the new one is complete.
        char part[600];
        snprintf(part, sizeof part, "%s.part", path);
        ok = write_package(part, temporary, progress);
        if (ok) { remove(path); ok = !rename(part, path); }
        if (!ok) { remove(part); snprintf(result->message, sizeof result->message, "Could not write the file. Is the SD card full?"); }
    }
    remove(temporary);
    return ok;
}
