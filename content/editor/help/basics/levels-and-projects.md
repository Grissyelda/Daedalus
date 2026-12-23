@order 4
# Levels and projects

A **project** is your game: its levels, materials, models and settings live in its own folder. A **level** is one map in it.

- **File > New Map** starts a level with a floor, a light and a player start. **File > Save As** saves a copy under a new name.
- Levels are listed in the [Content](panels/content) panel; double-click one to open it. A big one goes into the view a part at a time, with a bar showing how far it is.
- **File > New Project** makes a project from the template and asks whether it starts with the stylized or the realistic (PBR) look. **File > Open Project** switches to another; the editor restarts into it.
- The project's name is at the top right.

## Your game, in order

**Content > Levels** starts with your game: its levels in the order they're played.

- Drag a level up or down to change when it's played. The **+** beside another level adds it at the end; the **x** takes one out of the game, and the level itself stays.
- The button beside the **x** gives a level its name, such as *The Docks*. Players see it while the level loads and in their saved games.
- A new level has **Part of the game** ticked, so it goes in at the end. Leave it off for a level you only try things in.

To take the player on, give a door, button or trigger zone at the end of the level **Go to level: The next level** ([When / Do](things/rules)). You can change the order later without touching the card. After the last level, the game is over and the player is back at the menu.

**Play the game** plays from the first level, as players will. When you reach the next level, Daedalus opens it too, and builds it first if it has to, so pausing always shows the level you're in. **New game** in the [game's menu](play/game-menu) starts with the first level.

> At **Control**: the order is in `def/daedalus_levels.def`. Each saved level also holds the name of the one after it, so the original DOOM 3 can play them in order.

## Assets: what uses what

Everything your project brings in or makes (models, sounds, materials, pieces, levels) knows what uses it. Each keeps a hidden identity in its own file, so Daedalus still knows it after you rename its folder outside the editor: a level that used the old name gets a [Problem](panels/problems) with **Use the new name**.

## Opening an older project

A project made with an older Daedalus asks before anything changes. It lists what upgrading does; **Upgrade** first copies every file it changes into the project's `backups` folder, then changes them. **Not now** leaves the project as it is and asks again next time. A project from a newer Daedalus opens with a warning that saving may lose what the newer version added.
