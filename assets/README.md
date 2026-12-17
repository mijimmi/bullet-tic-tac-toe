# Assets

The build copies everything here next to the client executable, so code loads files with paths relative to `assets/`:

```c
Texture2D board = LoadTexture("assets/sprites/board.png");
```

| Folder | What goes in it | Format |
|---|---|---|
| `sprites/` | board, X and O marks, animations | PNG (transparent background) |
| `ui/` | buttons, panels, icons, backgrounds | PNG |
| `fonts/` | game fonts | TTF/OTF |
| `sounds/` | short effects (place mark, tick, win, lose) | WAV or OGG |
| `music/` | background loops | OGG |

**Naming:** `snake_case`, lowercase, no spaces. Name by what it is, then its state: `button_find_match_hover.png`, `mark_x.png`, `sfx_clock_tick.wav`.

**Size:** the window is 640×720. Draw at 1× for that size, or at 2× and scale down. Keep each file under a few MB.

**Sounds:** run a new effect through `python tools/level_sfx.py <file> assets/sounds/sfx_<name>.ogg` (needs ffmpeg and numpy) so it starts right away and is as loud as the others. Its place in the mix is the table in `client/src/audio/sfx.c`.

**Music:** the menu, queue and match tracks are the table at the top of `client/src/audio/music.c`. With several of a kind it picks one at random, never the same twice in a row.

**Credits:** anything not made by us gets a line in `assets/CREDITS.md` (name, author, license, link).

## Board and marks (placeholders until these exist)

The game screen draws the board and the X / O marks from these files if they're there, and from plain shapes if not. Drop them in and rebuild; no code changes. All the loading is in `client/src/gfx/pieces.c`.

| File | What | Size |
|---|---|---|
| `sprites/board.png` | the empty 3×3 grid, square | 360×360 (or 720×720 at 2×); stretched to fill the board area (340×340 on screen) |
| `sprites/mark_x.png` | one X, transparent background, square | 100×100 (or 200×200 at 2×); drawn centered in its cell with a 16% margin |
| `sprites/mark_o.png` | one O, likewise | same as `mark_x.png` |

The side colors the placeholders use (X red, O blue, to match the backdrop) are `pieces_side_color()` in the same file.
