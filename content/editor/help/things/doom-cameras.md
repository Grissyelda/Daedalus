@order 44
@alias cards/doomcamera md5camera func_cameraanim idCameraAnim
# DOOM 3's cameras

DOOM 3's own levels have cameras of two kinds. Both have a **Camera** card, and both can still be added to a level that uses DOOM 3's data. For a new cutscene of your own, a [Cutscene](panels/cutscene) is easier.

## One that moves

Its movement was made in another program and is kept in a file. Select it and its way shows in the level, as a green line.

- **Watch it** plays it in the view. **Stop** ends it early.
- **Make a cutscene of it** turns it into a [cutscene](panels/cutscene) with views you can change. It keeps its name, so the level's script and triggers go on using it, and it looks the same until you change it. `Ctrl+Z` brings the animation back.

> A cutscene made this way starts as DOOM 3's do: it plays every time it's set off, has no black bars, and the rest of the level stands still meanwhile. Its card changes all three.

## One that stays put

It works like one of your own: see [Cameras](things/cameras). DOOM 3's security cameras, the ones that turn and watch for the player, can be shown on a [Screen](things/screens) too.
