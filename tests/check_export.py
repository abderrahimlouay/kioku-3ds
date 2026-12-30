#!/usr/bin/env python3
"""Sends progress from the console to Anki and back: check_export.py CONSOLE DECKS WORK (see run.sh). Uses Anki's own library."""
import importlib.util, json, os, shutil, subprocess, sys, time
from datetime import datetime, timezone
from anki.collection import Collection, ExportAnkiPackageOptions, ImportAnkiPackageOptions, ImportAnkiPackageRequest
here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('merge', here + '/../anki-addon/merge.py'); m = importlib.util.module_from_spec(spec); sys.modules['merge'] = m; spec.loader.exec_module(m)
console, decks, work = map(os.path.abspath, sys.argv[1:4]); zone = os.environ.get('TZ', 'local')
work = os.path.join(work, 'export-' + zone.replace('/', '-')); shutil.rmtree(work, ignore_errors=True); os.makedirs(work)
checks = wrong = 0
def check(ok, *what):
    global checks, wrong; checks += 1
    if not ok: wrong += 1; print('line %d:' % sys._getframe(1).f_lineno, *what)
real = int(time.time()); shift = int(datetime.fromtimestamp(real).replace(tzinfo=timezone.utc).timestamp()) - real; local = real + shift
def do(db, when, *a):
    r = subprocess.run([console, work + '/' + db, str(when), *map(str, a)], capture_output=True, text=True, env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
    check(r.returncode == 0, a, r.stdout, r.stderr[-1500:]); return json.loads(r.stdout or '{}')
def take(col, path): col.import_anki_package(ImportAnkiPackageRequest(package_path=path, options=ImportAnkiPackageOptions(with_scheduling=True, with_deck_configs=True)))
def cards(col): return {(g, o): c for c, g, o in col.db.execute('select c.id,n.guid,c.ord from cards c join notes n on n.id=c.nid')}
def shot(col): return col.db.all('select * from cards order by id'), col.db.all('select * from revlog order by id')
file = work + '/k.apkg'
A = Collection(work + '/a.anki2'); take(A, decks + '/progress.apkg'); old = shot(A); ids = cards(A)
do('c.db', local - 200, 'import', decks + '/progress.apkg'); do('c.db', local - 180, 'study', 'Demo', 14)
r = do('c.db', local, 'export', file, ''); check(r == {'cards': 51, 'answers': 14, 'message': ''}, r)
import sqlite3
D = sqlite3.connect(work + '/c.db'); mine = {(g, o): row for g, o, *row in D.execute('select n.guid,c.ord,c.state,c.due,c.stability,c.difficulty,c.reps,c.last from cards c join notes n on n.id=c.note where c.id in (select card from answers)')}
def same(col, ids):
    for k, (state, due, s, d, reps, last) in mine.items():
        c = col.get_card(ids[k]); day = lambda t: (t - 14400) // 86400
        check(c.type == state and c.queue == (2 if state == 2 else 1), k, c.type, c.queue, state)
        if state == 2: check(c.due - col.sched.today == day(due) - day(local), k, 'due', c.due - col.sched.today, day(due) - day(local))
        else: check(abs(c.due - (due - shift)) < 2, k, c.due, due - shift)
        check(abs(c.memory_state.stability - s) < .01 and abs(c.memory_state.difficulty - d) < .01, k, c.memory_state, s, d); check(c.reps == reps, k, c.reps, reps)
# into the collection the cards came from
r = m.merge(A, file); check((r.updated, r.reviews, r.new_cards, r.kept, r.future) == (len(mine), 14, 0, 0, 0), r); same(A, ids)
new = [x for x in A.db.list('select id from revlog') if x not in {q[0] for q in old[1]}]; check(len(new) == 14 and all(real - 200 < x / 1000 <= real + 1 for x in new), 'times', new[:2], real)
touched = {ids[k] for k in mine}; check([c for c in old[0] if c[0] not in touched] == [c for c in shot(A)[0] if c[0] not in touched], 'other cards changed')
check(A.db.scalar('select count() from revlog where usn<>-1 and id>=?', min(new)) == 0, 'will not sync')
# the same file again changes nothing
b = shot(A); r = m.merge(A, file); check((r.updated, r.reviews, r.new_cards) == (0, 0, 0) and shot(A) == b, r)
# into an empty collection, with the add-on and with Anki's import alone
for alone in (False, True):
    B = Collection(work + '/b%d.anki2' % alone)
    if alone:
        B.import_anki_package(ImportAnkiPackageRequest(package_path=file, options=ImportAnkiPackageOptions(with_scheduling=True)))
    else:
        r = m.merge(B, file); check(r.new_cards == 51 and r.updated == 0, r); same(B, cards(B)); check(B.db.scalar('select count() from revlog') == 14)
    bi = cards(B); check(bi.keys() == ids.keys())
    for k in ids:
        a, c = A.get_card(ids[k]), B.get_card(bi[k])
        check(a.question() == c.question() and a.answer() == c.answer() and A.decks.name(a.did) == B.decks.name(c.did) and a.note().tags == c.note().tags, k, a.question(), c.question())
    text, fine = B.fix_integrity(); check(fine, text); B.close()
# edits: the later one wins
do('c.db', local + 5, 'edit', 'bonjour%', 'salut'); do('c.db', local + 5, 'edit', 'List the%', 'from the console'); do('c.db', local + 5, 'add', 'Mine::العربية')
n = A.get_note(A.find_notes('"Front:List the planets"')[0]); n['Front'] = 'from Anki'; A.update_note(n); A.db.execute('update notes set mod=? where id=?', real + 60, n.id)
do('c.db', local + 10, 'export', file, ''); r = m.merge(A, file); check(r.new_cards == 2 and r.updated == 0, r)
check(len(A.find_notes('Front:salut')) == 1 and len(A.find_notes('"Front:from Anki"')) == 1 and not A.find_notes('"Front:from the console" deck:Demo'), 'edits')
check(len(A.find_notes('"deck:Mine::العربية" "Back:مدرسة"')) == 1); check(A.db.scalar('select count() from notes where csum=0') == 0, 'csum')
# one deck only; its cards of other decks stay out
r = do('c.db', local, 'export', work + '/one.apkg', 'Demo::French'); check(r['cards'] == 3, r)
do('e.db', local, 'import', file); check(subprocess.run([console, work + '/e2.db', str(local), 'export', work + '/no.apkg', ''], capture_output=True).returncode == 1 and not os.path.exists(work + '/no.apkg'), 'empty')
# studied in Anki after the console: Anki's progress stays, the history is complete
k = next(k for k, v in mine.items() if v[0] == 2); C = Collection(work + '/c.anki2'); take(C, decks + '/progress.apkg'); ci = cards(C)[k]
C.db.execute('insert into revlog values(?,?,-1,3,5,4,2500,900,1)', (real + 5) * 1000, ci); b = C.db.first('select * from cards where id=?', ci)
r = m.merge(C, file); check(r.kept == 1 and r.updated == len(mine) - 1 and C.db.first('select * from cards where id=?', ci) == b, r)
C.close()
# a clock that is ahead
do('f.db', local + 9 * 86400, 'import', decks + '/progress.apkg'); do('f.db', local + 9 * 86400, 'study', 'Demo', 5); do('f.db', local + 9 * 86400 + 60, 'export', work + '/f.apkg', '')
b = shot(A); r = m.merge(A, work + '/f.apkg'); check(r.future > 0 and r.updated == r.reviews == 0 and shot(A) == b, r)
# not ours
for bad in (decks + '/legacy.apkg', decks + '/progress.apkg', __file__):
    try: m.merge(A, bad); check(False, bad)
    except m.NotKioku: check(True)
# and back: the next days were studied in Anki
do('c.db', local, 'import', file)
c = A.get_card(ids[k]); c.reps += 2; c.ivl = 30; c.due = A.sched.today + 33; A.update_card(c); check(A.fix_integrity()[1])
A.export_anki_package(out_path=work + '/back.apkg', limit=None, options=ExportAnkiPackageOptions(with_scheduling=True, with_deck_configs=False, with_media=False, legacy=True))
r = do('c.db', local + 5 * 86400, 'import', work + '/back.apkg'); check(r['progress'] == 1, r)
x = D.execute('select reps,(due-14400)/86400 from cards where note=(select id from notes where guid=?) and ord=?', k).fetchone(); check(x == (c.reps, (local - 14400) // 86400 + 33), x, c.reps)
r = do('c.db', local + 5 * 86400, 'import', work + '/back.apkg'); check(r['progress'] == 0, r)
A.close(); print('export, %s: %d checks, %d wrong' % (zone, checks, wrong)); sys.exit(wrong > 0)
