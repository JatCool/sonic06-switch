# Ukrainian localization

The game has no Ukrainian. This port tells it the language is English and replaces the text and the font pictures in memory
(`MarathonRecomp/patches/ukrainian_patches.cpp`). Plan and state: `docs/SWITCH_UKRAINIAN.md`.

| File | What it is |
|---|---|
| `text/<book>.json` | the translation: line key → text. `port`, `config` and `achievements` are this port's own |
| `GLOSSARY.md` | names, terms and rules of the translation |
| `uk_text.bin` | all of it in one file, embedded in the build |
| `uk_fonts.bin` | the drawn letters, embedded in the build |
| `uk_textures.bin` | the redrawn labels of the game's pictures (only the changed blocks), embedded in the build |
| `extract.js` | gets the English text out of your copy of the game into `out/uk/` (never commit that) |
| `check.js` | compares the translation with the English text |
| `batch.js` | makes batches of untranslated lines (`make`), saves translated ones into `text/` (`merge`), fills repeated lines (`same`) |
| `build.js` | writes `uk_text.bin` |
| `fontgen.cpp` | writes `uk_fonts.bin` |
| `texgen.cpp` | draws the labels for `uk_textures.bin` |
| `check_fonts.js` | compares the drawn letters with the Latin ones: line, height, width, thickness, brightness; `fonts.js` is its reader of the port's fonts |

After a change of the text (Node.js, no packages needed):

```
node extract.js <folder with "xenon" and "win32">   # once
node check.js --progress                            # --fit lists lines that may not fit their box
node build.js
```

Then build the game. In `text/config.json`, `Name` is an option, `Name#` its description, `Name=Value` a value and `Name=Value#` its description.

In a line, `$` stands for a button, a number or a voice, in the order of the original; `\n` ends a row and `\f` a page.

The letters are drawn from Rubik Regular and Bold, © 2015 Hubert & Fischer, SIL Open Font License 1.1. The fonts themselves are not in the repository.
To redraw: `g++ -std=c++20 -O2 -I../../thirdparty/imgui fontgen.cpp -o fontgen`, then `fontgen Rubik-Regular.ttf Rubik-Bold.ttf <out folder>`,
copy `uk_fonts.bin` here and run `node check_fonts.js <folder with "xenon", "win32" and "common">`: it has to say 0 errors. Look at `out/uk/fonts.pgm` too.
Then run `node ../boot_screen/compose.js`, the boot screen has a line in these letters.

Labels that are part of the game's pictures (PRESS START, RESULT, stage names…) are drawn by `texgen.cpp` into `uk_textures.bin`. To redraw: unpack `win32/archives/sprite.arc`,
`g++ -std=c++20 -O2 -static -I../../thirdparty/imgui -I../../thirdparty/stb texgen.cpp -o texgen`, `texgen Rubik-Bold.ttf <folder with "win32/sprite"> <work>`, compare `<work>/new` with `<work>/old` enlarged,
then `bc_diff <work>/old <work>/new uk_textures.bin` (host build of `tools/bc_diff`). It stops if a word does not fit; the work folder holds game textures, keep it out of git.

Letters that look like Latin ones (А, В, Е, І, о, с…) are not drawn at all, the game's own are shown (`GetLatinTwin` in `ukrainian_patches.cpp`).
