# Kioku: flashcards for the Nintendo 3DS

A flashcard app for the 3DS that opens **Anki decks** (`.apkg`) directly on the console and schedules reviews with **FSRS-6**, the algorithm of current Anki versions.

![The deck list and two cards](docs/screens.png)

> Runs on a real Old 3DS: Arabic text, importing, studying and the keyboard are confirmed there. Sounds, pictures and very large decks have only been tried in the Azahar emulator.

## What it does

- Imports `.apkg` and `.colpkg` files, old and new format, with their pictures, sounds and progress. No PC converter
- Imports `.txt` and `.csv` files: question, tab, answer
- Card templates: conditions, cloze deletions, furigana, colours, sizes, lists
- French, Arabic (with vowel marks), Hebrew, Russian, Greek, Japanese, Chinese, Korean, Thai, Hindi
- JPEG, PNG, GIF and BMP pictures; MP3, Ogg Vorbis, Opus and WAV sounds
- Again / Hard / Good / Easy by touch or buttons, undo, daily limits, sub-decks
- Add and edit cards on the console, skip, hide or delete them
- Its own touch keyboard: Arabic with vowel marks, Latin with French accents, numbers and symbols
- Statistics, dark theme, four text sizes

Not there yet: AnkiWeb sync, exporting back to Anki, WebP and SVG pictures, AAC sounds, rendered formulas.

## Using it

1. Copy `kioku.3dsx` to `3ds/kioku/` on the SD card (Homebrew Launcher), or install `kioku.cia` with FBI.
2. In Anki, export a deck as `.apkg` and copy it to `3ds/kioku/decks/`.
3. Choose **Import**. Keep the file there afterwards: pictures and sounds are read from it.

| Button | Deck list | Studying |
| --- | --- | --- |
| A | Study | Show answer / Good |
| B | | Again |
| X | Deck menu | Easy |
| Y | Add a card | Hard |
| L | Statistics | Undo |
| R | Import | Play the sound again |
| SELECT | Settings | Card menu |
| START | Quit | Back to the decks |
| Circle Pad | | Scroll |

On the keyboard: START is OK, SELECT cancels, B deletes, Y is a space, X changes between Arabic and Latin, L is shift, left and right move the cursor. The `3DS` key among the symbols opens the console's own keyboard for other languages.

<img src="docs/keyboard.png" width="300" alt="The Arabic keyboard">

Sound needs the console's DSP firmware (`3ds/dspfirm.cdc`), which Luma3DS or DSP1 can dump.

## Building

Needs Docker and Python 3.

```sh
./build.sh      # build-3ds/kioku.3dsx
./build-cia.sh  # build-3ds/kioku.cia
tests/run.sh    # tests on the PC: pip install anki fsrs pillow
```

| Folder | What it holds |
| --- | --- |
| `src/core` | Collection, scheduling, import, card templates and HTML. No 3DS code |
| `src/ui` | Screens, text layout, pictures, sound, SD card storage |
| `tests` | Real packages made by Anki's own library, scheduling compared with the reference FSRS library, damaged files |
| `tools` | Makes the fonts and the icon |
| `third_party` | SQLite, HarfBuzz, stb, dr_libs |

Also uses FreeType, FriBidi, libjpeg-turbo, opusfile, zlib and zstd from devkitPro. Fonts: Noto (SIL Open Font License 1.1) and DejaVu Sans. Not affiliated with Anki.
