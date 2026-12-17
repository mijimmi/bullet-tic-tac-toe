# Assets

The build copies everything here next to the client executable, so code loads files with paths relative to `assets/`:

```c
Texture2D board = LoadTexture("assets/sprites/board.png");
```

| Folder | What goes in it | Format |
|---|---|---|
| `sprites/` | the board, X and O marks, characters; small pixel icons in `sprites/icons/` | PNG (transparent background) |
| `animations/` | animation sheets: frames next to each other | PNG |
| `ui/` | buttons, panels, icons, backgrounds | PNG |
| `fonts/` | game fonts | TTF/OTF |
| `sounds/` | short effects (place mark, tick, win, lose) | WAV or OGG |
| `music/` | background loops | OGG |

**Naming:** `snake_case`, lowercase, no spaces. Name by what it is, then its state: `button_find_match_hover.png`, `mark_x.png`, `sfx_clock_tick.wav`.

**Size:** the window is 640×720. Draw at 1× for that size, or at 2× and scale down. Keep each file under a few MB.

**Sounds:** run a new effect through `python tools/level_sfx.py <file> assets/sounds/sfx_<name>.ogg` (needs ffmpeg and numpy) so it starts right away and is as loud as the others. Its place in the mix is the table in `client/src/audio/sfx.c`.

**Music:** the menu, queue and match tracks are the table at the top of `client/src/audio/music.c`. With several of a kind it picks one at random, never the same twice in a row.

**Credits:** anything not made by us gets a line in `assets/CREDITS.md` (name, author, license, link).

## Animations

Each sheet is one animation, its frames next to each other, left to right and then down. Repaint the frames and rebuild; keep the frame size and count.

| File | What | Frame | Frames |
|---|---|---|---|
| `slash.png` | the two cuts when an X lands | 54×54 | 28 |
| `hammer.png` | the ring and shockwaves when an O lands | 66×66 | 24 |
| `slash_win_row.png`, `_column`, `_diagonal_down`, `_diagonal_up` | the cut along a winning line for X | 186×16, 16×186, 166×166, 166×166 | 9 |
| `hammer_win.png` | the smash on a winning line for O | 268×268 | 31, 8 a row |
| `coin_x.png`, `coin_o.png` | the coin for sides: row 1 turns it from edge on to face on, row 2 grows it | 30×30 | 67 a row |
| `flame.png` | the win streak flame | 12×12 | 3 |

The slash and hammer sheets play at 60 frames a second (`client/src/gfx/strikes.c`). Sparks, cracks, lightning, the breaking board and the opening slash and smash are drawn in code: they come out different every time or stretch with the window.

## Board, marks and icons

Pixel art, one pixel per game pixel. Edit a PNG in any pixel editor and rebuild; no code changes as long as it keeps its name and size.

| File | What | Size |
|---|---|---|
| `sprites/board.png` | the empty 3×3 board with its frame | 114×114, drawn 342×342 |
| `sprites/mark_x.png`, `sprites/mark_o.png` | one X and one O, drawn centered in a cell | 26×26, drawn 78×78 |
| `sprites/icons/*.png` | stat and button icons, the HUDs' marks and round lights, alert icons | 5 to 12 pixels a side |

The board and marks are loaded in `client/src/gfx/pieces.c`. An icon is drawn by its file name, with `ui_icon_draw("crown", ...)` from `client/include/gfx/ui.h`.
