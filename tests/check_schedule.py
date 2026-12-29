#!/usr/bin/env python3
"""Compares schedule_dump's output (stdin) with the reference FSRS library (pip install fsrs)."""
import sys
from datetime import datetime, timezone
from fsrs import Scheduler, Card, Rating
n = bad = 0; last = None
for line in sys.stdin:
    p = line.split()
    if p[0] == 'card': s = Scheduler(desired_retention=float(p[1]), enable_fuzzing=False); c = Card(card_id=1); last = None; continue
    t = int(p[0]); when = datetime.fromtimestamp(t, timezone.utc)
    c, _ = s.review_card(c, Rating(int(p[1])), when); n += 1
    # the reference counts 24 hours, we count calendar days: the dump keeps both the same
    want = (int(c.state), c.step or 0, int((c.due - when).total_seconds())); got = (int(p[2]), int(p[3]), int(p[6]))
    if want != got or abs(c.stability - float(p[4])) > 1e-6 * c.stability or abs(c.difficulty - float(p[5])) > 1e-6:
        bad += 1
        if bad < 5: print('want', want, c.stability, c.difficulty, 'got', line.strip())
print(n, 'answers compared,', bad, 'differ'); sys.exit(bad > 0)
