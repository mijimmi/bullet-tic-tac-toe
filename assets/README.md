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

**Credits:** anything not made by us gets a line in `assets/CREDITS.md` (name, author, license, link).
