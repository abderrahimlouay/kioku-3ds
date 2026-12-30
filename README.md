<img src="docs/img/icon.png" width="72" alt="">

# Kioku: Anki flashcards on the Nintendo 3DS

[![Latest release](https://img.shields.io/github/v/release/abderrahimlouay/kioku-3ds)](https://github.com/abderrahimlouay/kioku-3ds/releases/latest)

A flashcard app that opens **Anki decks** (`.apkg`) directly on the console and schedules reviews with **FSRS**, as current versions of Anki do. Full Arabic support, with its own touch keyboard.

**[Website and install guide](https://abderrahimlouay.github.io/kioku-3ds/)** · **[Download](https://github.com/abderrahimlouay/kioku-3ds/releases/latest)**

![The deck list, an Arabic card and the Arabic keyboard](docs/img/readme.png)

## Install

You need a 3DS, 2DS or New 3DS that can run homebrew ([guide](https://3ds.hacks.guide)).

**With the camera:** open **FBI → Remote Install → Scan QR Code** and scan this:

<img src="docs/img/install-qr.png" width="200" alt="QR code for kioku.cia">

**By hand:** download [`kioku.cia`](https://github.com/abderrahimlouay/kioku-3ds/releases/latest/download/kioku.cia), copy it to the SD card and install it with FBI. For the Homebrew Launcher, copy [`kioku.3dsx`](https://github.com/abderrahimlouay/kioku-3ds/releases/latest/download/kioku.3dsx) to the `3ds` folder instead.

## Add your decks

1. In Anki: **File → Export → Anki Deck Package (.apkg)**, with media.
2. Copy the file to `3ds/kioku/decks` on the SD card.
3. In Kioku choose **Import**. Keep the file there: pictures and sounds are read from it.

Text files work too (`.txt`, `.csv`): question, tab, answer, one card on each line.

## What it does

- Imports `.apkg` and `.colpkg`, old and new format, with pictures, sounds and progress. No PC converter
- Card templates: conditions, cloze deletions, furigana, colours, sizes, lists
- French, Arabic (with vowel marks), Hebrew, Russian, Greek, Japanese, Chinese, Korean, Thai, Hindi
- JPEG, PNG, GIF and BMP pictures; MP3, Ogg Vorbis, Opus and WAV sounds
- Again / Hard / Good / Easy by touch or buttons, undo, daily limits, sub-decks
- Add and edit cards on the console with a touch keyboard: Arabic, Latin with accents, symbols
- Statistics, dark theme, four text sizes

Not there yet: AnkiWeb sync, exporting back to Anki, WebP and SVG pictures, AAC sounds, typeset formulas.

Tested on a real Old 3DS: Arabic text, importing, studying and the keyboard. Sounds, pictures and very large decks have only been tried in the Azahar emulator so far.

## Buttons

| Button | Deck list | Studying | Keyboard |
| --- | --- | --- | --- |
| A | Study | Show answer / Good | |
| B | | Again | Delete |
| X | Deck menu | Easy | Arabic / Latin |
| Y | Add a card | Hard | Space |
| L | Statistics | Undo | Shift |
| R | Import | Play the sound again | |
| SELECT | Settings | Card menu | Cancel |
| START | Quit | Back to the decks | OK |
| Circle Pad | | Scroll | |

The `3DS` key among the symbols opens the console's own keyboard, for other languages.

**No sound?** Homebrew needs the console's DSP firmware (`3ds/dspfirm.cdc`). Run DSP1 once or dump it from the Luma3DS menu.

**Backup:** cards and progress are in `3ds/kioku/collection.db`.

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
| `src/ui` | Screens, keyboard, text layout, pictures, sound, SD card storage |
| `tests` | Real packages made by Anki's own library, scheduling compared with the reference FSRS library, damaged files |
| `tools` | Makes the fonts and the icon |
| `docs` | The website |

## Licence

Kioku's own code is under the [MIT licence](LICENSE). The libraries in `third_party`, the fonts in `romfs/fonts` and the console picture on the website belong to their authors and keep their own terms.

## Credits

SQLite, HarfBuzz, FreeType, FriBidi, stb, dr_libs, libjpeg-turbo, Opus, zlib, zstd, libctru and citro2d. Fonts: Noto and DejaVu Sans. Their licences are in [`licenses`](licenses).

A fan project, not affiliated with Anki or Nintendo. The console picture on the website is a template by NintenToadArt.
