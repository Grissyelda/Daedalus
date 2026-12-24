@order 40
@alias cards/doomcamera md5camera func_cameraanim func_cameraview idCameraAnim idCameraView security
# DOOM 3's cameras

DOOM 3's own levels have cameras of two kinds. Both have a **Camera** card, and both can still be added to a level that uses DOOM 3's data. For a new cutscene of your own, a [Cutscene](panels/cutscene) is easier.

## One that moves

Its movement was made in another program and is kept in a file. Select it and its way shows in the level, as a green line.

- **Watch it** plays it in the view. **Stop** ends it early.
- **Make a cutscene of it** turns it into a [cutscene](panels/cutscene) with views you can change. It keeps its name, so the level's script and triggers go on using it, and it looks the same until you change it. `Ctrl+Z` brings the animation back.

> A cutscene made this way starts as DOOM 3's do: it plays every time it's set off, has no black bars, and the rest of the level stands still meanwhile. Its card changes all three.

## One that stays put

The player looks through it for a while: a security camera, or a look at the door they just opened.

- **Look through it** takes you to where it is.
- **Put it where I am**: fly to what the player should see, then press this.
- **Lens**: low zooms in, high shows it all.
- **Shows when it's set off**: a button, a [trigger zone](things/trigger-zones) or a rule shows it to the player, and setting it off again gives them their own view back. With this off, only a script can show it.

> At **Understand**, **Looks at** keeps a thing in the middle of its picture, and **Moves with** puts the camera on a thing that moves.
