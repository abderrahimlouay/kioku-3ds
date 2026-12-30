"""Merges a package written by Kioku into an Anki collection. Works without Anki's windows (tests/check_export.py uses it so).

Anki's own import adds cards that are missing but never changes the progress of cards it has. That part is done here.
"""
import json
import os
import sqlite3
import tempfile
import time
import zipfile
from dataclasses import dataclass
from datetime import datetime, timedelta

from anki.cards import FSRSMemoryState
from anki.collection import ImportAnkiPackageOptions, ImportAnkiPackageRequest
from anki.import_export_pb2 import ImportAnkiPackageUpdateCondition

DAY = 86400


class NotKioku(Exception):
    pass


@dataclass
class Result:
    new_cards: int = 0    # were not in Anki
    updated: int = 0      # took the progress of the 3DS
    reviews: int = 0      # answers added to the history
    kept: int = 0         # were studied in Anki after the 3DS: only the history was added
    filtered: int = 0     # are in a filtered deck now, and were left alone
    future: int = 0       # answered in the future: the clock of the 3DS is wrong


def real_time(local: int) -> int:
    """The 3DS knows only its own local time. We take it to be the local time of this computer."""
    return int((datetime(1970, 1, 1) + timedelta(seconds=local)).timestamp()) if local > DAY else 0


def local_day(real: float) -> int:
    """The day as Kioku counts it: it changes at 4 in the morning."""
    return ((datetime.fromtimestamp(real) - datetime(1970, 1, 1)) // timedelta(seconds=1) - 4 * 3600) // DAY


def _open(path: str, folder: str) -> sqlite3.Connection:
    try:
        with zipfile.ZipFile(path) as z:
            z.extract("collection.anki2", folder)
        db = sqlite3.connect(os.path.join(folder, "collection.anki2"))
        if json.loads(db.execute("SELECT conf FROM col").fetchone()[0]).get("kioku") == 1:
            return db
        db.close()
    except (zipfile.BadZipFile, KeyError, ValueError, TypeError, sqlite3.DatabaseError):
        pass
    raise NotKioku("This file was not made by Kioku. Use Anki's own File > Import for other packages.")


def merge(col, path: str, now: float | None = None) -> Result:
    now = now or time.time()
    result = Result()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        db = _open(path, folder)
        try:
            _real_times(db)
            db.commit()
            fixed = os.path.join(folder, "fixed.apkg")
            answers: dict[int, list] = {}
            for row in db.execute("SELECT id,cid,ease,ivl,lastIvl,factor,time,type FROM revlog ORDER BY id"):
                answers.setdefault(row[1], []).append(row)
            late = {cid for cid, rows in answers.items() if rows[-1][0] > (now + 3600) * 1000}
            result.future = len(late)
            first = (db.execute("SELECT crt FROM col").fetchone()[0] - 4 * 3600) // DAY
            ours = {}  # card of the package -> card of Anki, for those that Anki has already
            cards = db.execute("SELECT c.id,n.guid,c.ord,c.type,c.due,c.ivl,c.reps,c.lapses,c.left,c.data FROM cards c JOIN notes n ON n.id=c.nid").fetchall()
            known = {(guid, ord): cid for cid, guid, ord in col.db.execute("SELECT c.id,n.guid,c.ord FROM cards c JOIN notes n ON n.id=c.nid")}
            for card in cards:
                if (card[1], card[2]) in known:
                    ours[card[0]] = known[card[1], card[2]]
            db.executemany("DELETE FROM revlog WHERE cid=?", [(c,) for c in late])
            db.commit()
        finally:
            db.close()
        with zipfile.ZipFile(fixed, "w", zipfile.ZIP_DEFLATED) as z:
            z.write(os.path.join(folder, "collection.anki2"), "collection.anki2")
            z.writestr("media", "{}")
        # New cards with their progress, and notes that were changed on the 3DS after they were changed here.
        before = col.card_count()
        col.import_anki_package(ImportAnkiPackageRequest(package_path=fixed, options=ImportAnkiPackageOptions(
            with_scheduling=True, with_deck_configs=False, merge_notetypes=False,
            update_notes=ImportAnkiPackageUpdateCondition.IMPORT_ANKI_PACKAGE_UPDATE_CONDITION_IF_NEWER,
            update_notetypes=ImportAnkiPackageUpdateCondition.IMPORT_ANKI_PACKAGE_UPDATE_CONDITION_NEVER)))
        result.new_cards = col.card_count() - before

    changed, history = [], []
    today = local_day(now)
    for number, _guid, _ord, kind, due, ivl, reps, lapses, left, data in cards:
        rows = answers.get(number)
        if not rows or number not in ours or number in late:
            continue
        cid = ours[number]
        # The numbers are the times of the answers, so the same file can be opened twice.
        have = {i for i in col.db.list("SELECT id FROM revlog WHERE cid=?", cid)}
        last = max(have, default=0)
        missing = [r for r in rows if r[0] not in have]
        history += [(r[0], cid, r[2], r[3], r[4], r[5], r[6], r[7]) for r in missing]
        if not missing:
            continue
        if rows[-1][0] <= last:
            result.kept += 1
            continue
        card = col.get_card(cid)
        if card.odid:
            result.filtered += 1
            continue
        card.type = kind
        if card.queue != -1:  # a card suspended in Anki stays suspended
            card.queue = 2 if kind == 2 else 1
        card.due = col.sched.today + first + due - today if kind == 2 else due
        card.ivl, card.reps, card.lapses, card.left = ivl, max(reps, card.reps), max(lapses, card.lapses), left
        if card.factor < 1300:
            card.factor = 2500
        memory = json.loads(data or "{}")
        if memory.get("s"):
            card.memory_state = FSRSMemoryState(stability=memory["s"], difficulty=memory["d"])
        if hasattr(card, "last_review_time"):
            card.last_review_time = rows[-1][0] // 1000
        changed.append(card)
    if history:
        usn = col.usn()
        taken = set(col.db.list("SELECT id FROM revlog WHERE id>=?", min(h[0] for h in history)))
        unique = []
        for id, *rest in sorted(history):
            while id in taken:
                id += 1
            taken.add(id)
            unique.append((id, usn, *rest))
        col.db.executemany("INSERT INTO revlog(id,usn,cid,ease,ivl,lastIvl,factor,time,type) VALUES(?,?,?,?,?,?,?,?,?)", unique)
    if changed:
        col.update_cards(changed)
    result.updated, result.reviews = len(changed), len(history)
    return result


def _real_times(db: sqlite3.Connection) -> None:
    rows = db.execute("SELECT id FROM revlog ORDER BY id").fetchall()
    # Through negative numbers, so that a moved time never meets one that is still to be moved.
    db.executemany("UPDATE OR IGNORE revlog SET id=? WHERE id=?", [(-(real_time(i // 1000) * 1000 + i % 1000), i) for i, in rows])
    db.execute("DELETE FROM revlog WHERE id>0")
    db.execute("UPDATE revlog SET id=-id")
    db.create_function("real_time", 1, real_time)
    db.execute("UPDATE notes SET mod=real_time(mod)")
    db.execute("UPDATE cards SET mod=real_time(mod), due=CASE WHEN type IN(1,3) THEN real_time(due) ELSE due END,"
               " data=CASE WHEN data='' THEN '' ELSE json_set(data,'$.lrt',real_time(json_extract(data,'$.lrt'))) END")
