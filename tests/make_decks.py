#!/usr/bin/env python3
"""Makes real .apkg files with Anki's own library: make_decks.py FOLDER (needs `pip install anki pillow`)."""
import os, sys, wave, struct, math, io, shutil
from anki.collection import Collection, ExportAnkiPackageOptions
from anki.exporting import AnkiPackageExporter
from anki.collection import DeckIdLimit
from PIL import Image, ImageDraw
out = os.path.abspath(sys.argv[1]); os.makedirs(out, exist_ok=True)
base = os.path.join(out, 'col'); shutil.rmtree(base, ignore_errors=True); os.makedirs(base)
col = Collection(os.path.join(base, 'collection.anki2'))
def add(model, deck, *fields, tags=()):
    m = col.models.by_name(model); n = col.new_note(m)
    for i, f in enumerate(fields): n.fields[i] = f
    n.tags = list(tags); col.add_note(n, col.decks.id(deck)); return n
im = Image.new('RGB', (900, 600), (40, 90, 160)); d = ImageDraw.Draw(im); d.ellipse((250, 100, 650, 500), fill=(250, 200, 60))
im.save(base + '/sun.jpg', quality=88); im.resize((300, 200)).save(base + '/sun.png')
with wave.open(base + '/beep.wav', 'wb') as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050)
    w.writeframes(b''.join(struct.pack('<h', int(9000 * math.sin(i * .12))) for i in range(22050)))
os.system('ffmpeg -loglevel error -y -i %s/beep.wav %s/beep.mp3; ffmpeg -loglevel error -y -i %s/beep.wav -c:a libvorbis %s/beep.ogg' % ((base,) * 4))
for f in ('sun.jpg', 'sun.png', 'beep.wav', 'beep.mp3', 'beep.ogg'): col.media.add_file(base + '/' + f)
add('Basic', 'Demo::French', 'la <b>pomme</b>', 'the apple<br><i>une pomme rouge</i>', tags=['food'])
add('Basic (and reversed card)', 'Demo::French', 'bonjour', 'hello')
add('Basic', 'Demo::Arabic', 'مَا مَعْنَى كَلِمَة <b>book</b> بِالعَرَبِيَّة؟', 'كِتَاب <span style="color:#d03030">(جمع: كُتُب)</span>')
add('Basic', 'Demo::Arabic', 'السلام عليكم — العدد 1962', '<div dir="rtl">وعليكم السلام ورحمة الله وبركاته، هذا نص طويل لاختبار تقسيم الأسطر على الشاشة العلوية للجهاز</div>')
add('Basic', 'Demo::Japanese', '猫が好きです。', 'ねこ が すき です<br>I like cats [sound:beep.mp3]')
add('Basic', 'Demo::Media', 'What is this?<br><img src="sun.jpg">', 'The sun [sound:beep.ogg]<br><img src="sun.png">')
add('Cloze', 'Demo::Science', 'Water is {{c1::H<sub>2</sub>O}} and boils at {{c2::100 °C::temperature}}.', 'At sea level &amp; 1 atm')
add('Basic (type in the answer)', 'Demo::Science', 'Speed of light?', '299 792 458 m/s')
add('Basic', 'Demo::Science', 'List the planets', '<ul><li>Mercury</li><li>Venus</li><li>Earth</li></ul><table><tr><td>a</td><td>b</td></tr></table>')
for i in range(40): add('Basic', 'Demo::Numbers', '%d × 7' % i, str(i * 7))
# some progress
col.decks.select(col.decks.id('Demo::Numbers'))
for i in range(8):
    c = col.sched.getCard(); c.start_timer(); col.sched.answerCard(c, 4 if i % 2 else 3)
did = col.decks.id('Demo')
for name, legacy, sched in (('new', False, False), ('legacy', True, False), ('progress', False, True)):
    p = os.path.join(out, name + '.apkg')
    if os.path.exists(p): os.remove(p)
    col.export_anki_package(out_path=p, limit=DeckIdLimit(did), options=ExportAnkiPackageOptions(
        with_scheduling=sched, with_deck_configs=sched, with_media=True, legacy=legacy))
big = Collection(os.path.join(base, 'big.anki2')); m = big.models.by_name('Basic (and reversed card)'); did = big.decks.id('Big')
from anki.collection import AddNoteRequest
reqs = []
for i in range(5000):
    n = big.new_note(m); n.fields = ['word number %d with some more text to be realistic' % i, 'the translation of %d, also <b>with</b> some length' % i]; reqs.append(AddNoteRequest(n, did))
big.add_notes(reqs)
big.export_anki_package(out_path=os.path.join(out, 'big.apkg'), limit=DeckIdLimit(did), options=ExportAnkiPackageOptions(with_scheduling=False, with_deck_configs=False, with_media=True, legacy=False))
