# Kioku: flashcards for the Nintendo 3DS

A flashcard app for the 3DS that opens **Anki decks** (`.apkg`) directly on the console and schedules reviews with **FSRS-6**, the algorithm used by current versions of Anki.

> Work in progress. The core (import, scheduling, card rendering) is done and tested on a PC; the 3DS interface is being built.

## Layout

| Folder | What it holds |
| --- | --- |
| `src/core` | Collection, scheduling, import, card templates and HTML. No 3DS code |
| `src/ui` | The 3DS side |
| `tests` | `tests/run.sh` tests the core on a PC with real packages made by Anki's own library, and compares scheduling with the reference FSRS library |
| `tools/fonts.py` | Makes the fonts in `romfs/fonts` |
| `third_party` | SQLite, HarfBuzz, stb, dr_libs |

Fonts: Noto (SIL Open Font License 1.1) and DejaVu Sans. Not affiliated with Anki.
