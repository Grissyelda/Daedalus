@order 12
@alias cards/cutscene cutscene cinematic camera film movie intro ending sequencer timeline record shot
# Cutscenes

A cutscene takes the player's view for a while: its camera moves through the level, and things happen at the times you give them. Make one with **Logic > Cutscene**, and the **Cutscene** panel opens.

## The camera

1. Fly to where the camera should start, and press **Add this view**.
2. Fly to where it should go next, and add another. It comes 2 seconds later, and the camera moves smoothly from one to the next.
3. Press **Play** on the panel to watch, or drag along the times at the top.

- Drag a view's mark along to change when it's reached. **Delete** takes the picked one away.
- **Change view 2** takes that view again from where you're looking now.
- **Cut to it** jumps to a view instead of moving there: a new shot.
- **Record**: fly, and the camera does what you did. **Stop recording** leaves only the views it needs, to change like any others.

The green line in the level is the camera's way, with a small frame at each view. Move the cutscene itself, and all of it moves along.

## What happens in it

Its [When/Do card](things/rules) says **When it starts**. Each line you add starts at the time the panel shows, and has a row of its own there; drag its mark to change when. Open a door, move a [mover](things/movers), show words, play a sound, give an objective.

## Setting it off

Something has to: on the **player start**'s card, **Set off** the cutscene, for one at the beginning of the level. Or a [trigger zone](things/trigger-zones), a button, a door, a monster's death.

**Try it** plays the level and starts the cutscene at once.

## In the game

- The player can't move or be hurt meanwhile, and gets their view back when it's over.
- `Esc` skips it: everything in it still happens, only at once.
- **Only the first time** and **Black bars** are on its card.

## Deeper

> At **Understand**, the panel sets how much each view sees (**Lens**: low zooms in), its **Tilt**, and how it's reached: evenly, or starting and ending gently. The card adds **Starts from the player's eyes** and **Ends at the player's eyes**, how long it **Lasts**, whether doors and movers go on during it, and what monsters do.

> At **Control**, each view's place and angles as numbers. It's kept in the level as one setting for each view: `camera1` is `time x y z pitch yaw roll lens ease`, measured from the cutscene.

> A cutscene with no views doesn't take the player's view: it's a list of things that happen in time while they play on.
