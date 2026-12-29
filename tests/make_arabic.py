#!/usr/bin/env python3
"""Makes Arabic.apkg, a deck to check Arabic on the console: make_arabic.py FOLDER (needs `pip install anki`)."""
import os, sys, tempfile
from anki.collection import Collection, ExportAnkiPackageOptions, DeckIdLimit
out = os.path.join(os.path.abspath(sys.argv[1]), 'Arabic.apkg')
col = Collection(os.path.join(tempfile.mkdtemp(), 'collection.anki2'))
def add(model, deck, *fields):
    n = col.new_note(col.models.by_name(model))
    for i, f in enumerate(fields): n.fields[i] = f
    col.add_note(n, col.decks.id('العربية::' + deck))
for ar, fr in (('كِتَابٌ', 'un livre'), ('مَدْرَسَةٌ', 'une école'), ('بَيْتٌ', 'une maison'), ('مَاءٌ', "de l'eau"), ('شَمْسٌ', 'le soleil'),
               ('قَمَرٌ', 'la lune'), ('صَدِيقٌ', 'un ami'), ('سَيَّارَةٌ', 'une voiture'), ('تُفَّاحَةٌ', 'une pomme'), ('لَيْلٌ', 'la nuit')):
    add('Basic (and reversed card)', 'مفردات', ar, fr)
add('Basic', 'اختبار الخط', 'الحروف المتصلة:<br>ببب تتت ححح ععع ههه ككك', 'لا &nbsp; لأ &nbsp; لإ &nbsp; لآ<br>سلام، الأول، الإسلام، الآن')
add('Basic', 'اختبار الخط', 'ما هي عاصمة الجزائر؟', 'مدينة <b>الجزائر</b> <i>(Alger)</i>')
add('Basic', 'اختبار الخط', 'متى استقلت الجزائر؟', 'يوم 5 جويلية <b>1962</b> (٥ جويلية ١٩٦٢)')
add('Basic', 'اختبار الخط', 'أضف الألوان: <span style="color:#c00000">أحمر</span>، <span style="color:#008000">أخضر</span>، <span style="color:#0000c0">أزرق</span>', 'ألوان &laquo;مختلفة&raquo; في <u>كلمة</u> وا<span style="color:#c00000">حد</span>ة')
add('Basic', 'اختبار الخط', 'نص طويل للتمرير', 'اللغة العربية من أكثر اللغات انتشارا في العالم، ويتحدث بها مئات الملايين من الناس. تكتب من اليمين إلى اليسار، وتتصل حروفها بعضها ببعض، ويتغير شكل الحرف حسب موضعه في الكلمة: في أولها أو وسطها أو آخرها.<br><br>إذا كنت تقرأ هذا السطر فقد نجح التمرير.')
add('Cloze', 'اختبار الخط', 'عاصمة فرنسا هي {{c1::باريس}} وعاصمة اليابان هي {{c2::طوكيو::مدينة}}.')
if os.path.exists(out): os.remove(out)
col.export_anki_package(out_path=out, limit=DeckIdLimit(col.decks.id('العربية')), options=ExportAnkiPackageOptions(with_scheduling=False, with_deck_configs=False, with_media=True, legacy=False))
