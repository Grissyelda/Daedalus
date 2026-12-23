@order 3
# Undo and saving

- `Ctrl+Z` undoes, `Ctrl+Y` redoes. The arrows at the top right do the same, and their tooltips say what they'll undo.
- `Ctrl+S` saves the level. A dot after the level's name at the top means it has unsaved changes.
- Play and Build save first, so the game always gets what you see.
- Opening another level saves the one that's open, so work is never lost by switching.
- **If Daedalus or the computer stops suddenly,** your work isn't gone. While something is unsaved, a copy is kept every minute (`editor_autosave`, in seconds). The next time Daedalus opens it asks **Bring back what you had?** Bringing a level back is a change like any other: look at it, then save it, or undo it.

Undo also covers what a change keeps in files of its own: a [piece](pieces/pieces), the order of your levels, and a [model](cards/model)'s size, turn and ragdoll. Undoing puts the old one back. The version before each save is also kept beside it as a `.bak` file.
