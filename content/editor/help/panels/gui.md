@order 11
@alias gui guis hud menu menus screen screens interface windowdef ui user interface pda readable
# GUI

The **GUI** panel (in the View menu) is where HUDs, menus and the screens on walls are made. DOOM 3 calls them GUIs and keeps each one in a `.gui` file under `guis/`. The panel shows a GUI exactly as the game draws it, because the game draws it.

## Opening one

- **Open** lists every GUI in your project, and in the game it's made for. Type to find one.
- The middle of the panel is the screen, 640 by 480 the way DOOM 3 measures it, drawn by the game itself.
- On the left is every window in the GUI, inside the one it belongs to. A greyed name is hidden until something shows it. Click one to pick it.

## Moving and resizing

- Click a window on the screen to pick it, and drag it to move it. Drag a corner to resize it.
- **Snap** keeps moves to steps of 8. The arrow keys nudge it by 1, or by 8 with `Shift`.
- A window whose place is worked out while the game runs (it follows something) can't be dragged. The panel says so.
- `Ctrl+Z` undoes and `Ctrl+Y` redoes. `Ctrl+S` or **Save** saves.

## Settings (Understand)

- At **Understand**, the right side lists the picked window's settings: where it is, its colours, its picture, its words. Hover a setting's name to see what it does.
- Type a new value and press `Enter`. **Add a setting** gives it one it doesn't have yet. The cross takes one off.
- **What it does** lists its events: when it's clicked, when time passes, when the game tells it something.

## Your file stays yours

- Daedalus only rewrites what you change. Comments, the order of things, `#define`s and everything it doesn't show stay exactly as they were, so a GUI opened and saved without a change is the same file.
- A DOOM 3 GUI you change is saved in your mod, never over the game's own.
- If part of a file can't be read, the panel says which line, and shows what came before it.

## Coming next

Templates for a HUD, a menu and a screen on a wall, widgets you stamp in, buttons that use When / Do cards, layouts that fit every screen, animation, and previews at the Steam Deck's size.
