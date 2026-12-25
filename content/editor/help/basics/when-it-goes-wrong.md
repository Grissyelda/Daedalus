@order 8
@alias trouble troubleshooting broken wrong errors stuck fix leak leaks dark black lost missing crash slow fall falling nothing happens
# When something goes wrong

Start with [Problems](panels/problems) at the bottom of the window. It checks the level as you work, says what's wrong in plain words, and often has a button that fixes it. If it's empty, look for what you see here.

## In the editor

- **I can't see my level.** Pick something in the Outliner on the left and press `F` to go to it.
- **Something I made has gone.** `Ctrl+Z` brings it back, a step at a time.
- **I can't find a tool or a button.** Press `Ctrl+K` and type what you want. If the [depth switch](basics/depth) is at **Create**, some settings are hidden: try **Understand**.
- **The panels are in a mess.** **View > Reset layout**.
- **Everything is too small to read.** **View > Text size**.
- **A surface shows a checkerboard.** Its picture or material is missing. Paint it with another, or see Problems for its name.
- **Daedalus closed by itself.** Open it again: it offers to bring back what you had. See [Undo and saving](basics/undo-and-saving).

## When I play

- **It says the level leaks.** There's a gap to the empty space outside. Press **Show** in Problems and follow the red line to the gap. Close it and build again. See [Building](play/building).
- **It says the game stopped.** Something in the level is more than the game can go on with. If the window has a **Show** button, that's the thing: change it, or take it away and play again. **Undo** what you did last if there's none.
- **It's too dark.** Add a [light](things/lights), or raise the **Fill light** in the level's settings.
- **I fall out of the level.** The player start is outside the walls or inside a brush, or the floor has a gap. Move it a little above the floor.
- **I'm stuck in a doorway.** The player needs a gap at least 32 wide and 74 high; 96 by 112 is comfortable.

## Something doesn't happen

Play again, pause with `Esc` and open the [play log](play/play-log): it lists what went off, and when.

- **It isn't in the log.** Nothing set it off. Select it: at **Understand**, its **Set off by** card lists what does. A trigger zone set to **Only the first time** goes off once.
- **It's in the log, but nothing changed.** Something else may have undone it, or it did it out of sight. A mover set off twice goes there and back.
- **A door won't open.** It's **Locked**, or its card says **Opens for** a key the player hasn't got.
- **A sound can't be heard.** The speaker is too far away, or it waits to be set off.
- **A cutscene doesn't start.** Something has to set it off: the player start, for one at the beginning. See [Cutscenes](panels/cutscene).

## It's slow

[Performance](panels/performance) says whether it's too much, and where in the level. Large lights that overlap are the usual cause.

> Still stuck? The page of whatever you've selected opens with `Shift+F1`, and [Words](basics/words) says what the words mean.
