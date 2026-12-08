@order 4
# Levels and projects

A **project** is your game: its levels, materials, models and settings live in its own folder. A **level** is one map in it.

- **File > New Map** starts a level with a floor, a light and a player start. **File > Save As** saves a copy under a new name.
- Levels are listed in the [Content](panels/content) panel; double-click one to open it.
- **File > New Project** makes a project from the template and asks whether it starts with the stylized or the realistic (PBR) look. **File > Open Project** switches to another; the editor restarts into it.
- The project's name is at the top right.

## Assets: what uses what

Everything your project brings in or makes (models, sounds, materials, pieces, levels) knows what uses it. Each keeps a hidden identity in its own file, so Daedalus still knows it after you rename its folder outside the editor: a level that used the old name gets a [Problem](panels/problems) with **Use the new name**.

## Opening an older project

A project made with an older Daedalus asks before anything changes. It lists what upgrading does; **Upgrade** first copies every file it changes into the project's `backups` folder, then changes them. **Not now** leaves the project as it is and asks again next time. A project from a newer Daedalus opens with a warning that saving may lose what the newer version added.
