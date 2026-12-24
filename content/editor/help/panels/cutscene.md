@order 12
@alias cards/cutscene cutscene cinematic camera film movie intro ending sequencer timeline record shot daedalus_cutscene idCutscene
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

![The camera's way in the level, and its views on the panel.](pictures/cutscene.jpg)

## What happens in it

Its [When/Do card](things/rules) says **When it starts**. Each line you add starts at the time the panel shows, and has a row of its own there; drag its mark to change when. Open a door, move a [mover](things/movers), show words, play a sound, give an objective.

## Things, lights, sounds and fades

**Something else** adds what changes besides the camera, at the time the panel shows:

- **Move a thing**: anything in the level. It's selected for you: move and turn it with the usual tools to where it should be at that time, then press **Keep it**. In the level itself it goes back to its place; it only moves when the cutscene plays. The orange line is its way.
- **Change a light**: its colour at that time. Black is off.
- **Play a sound or music**: one of your [sounds](things/sounds), heard everywhere, starting at that time. Later, **Fade out** makes it quieter until it's gone. Pick a mark on its row to change how loud it is; between two marks it changes evenly.
- **Fade to black**, and **Fade in from black**. Each takes a second; its two marks say when it starts and ends, and pick another colour.

Each gets a row of its own. Double-click on a row to add a mark at that time, and drag a mark to change when. Pick one to change it above the rows.

A view can also **look at** something: pick the camera's mark and change **Looks where you did**. The camera keeps it in the middle of the picture, however either of them moves. It can be a thing, or the player.

A sound that repeats stops when the cutscene is over; one that doesn't rings on to its end. Skipping stops them all.

> A sound that comes from somewhere, like a door's, is better as a **Do** line on its card, or on the door itself.

When the cutscene is over, or skipped, things stay where it left them. A [mover](things/movers) that's also set off by a rule should be moved by one or the other, not both.

## Setting it off

Something has to: on the **player start**'s card, **Set off** the cutscene, for one at the beginning of the level. Or a [trigger zone](things/trigger-zones), a button, a door, a monster's death.

**Try it** plays the level and starts the cutscene at once.

## In the game

- The player can't move or be hurt meanwhile, and gets their view back when it's over.
- `Esc` skips it: everything in it still happens, only at once.
- **Only the first time** and **Black bars** are on its card.

## Deeper

> At **Understand**, the panel sets how much each view sees (**Lens**: low zooms in), its **Tilt**, and how it's reached: evenly, or starting and ending gently. A view can also **move with** a thing, as if the camera were fixed to it: a lift, a door, a cart. Change **Stays where you put it**, and give the next view the same thing, so it rides all the way between them. The card adds **Starts from the player's eyes** and **Ends at the player's eyes**, how long it **Lasts**, whether doors and movers go on during it, and what monsters do.

> At **Control**, each view's place and angles as numbers. It's kept in the level as one setting for each view: `camera1` is `time x y z pitch yaw roll lens ease`, measured from the cutscene. A thing that moves is `thing1` (its name) and `thing1_1` with `time x y z pitch yaw roll ease`, measured from where it stands in the level; a light is `light1` and `light1_1` with `time red green blue ease`; a sound is `sound1` and `sound1_1` with `time loudness ease`; a fade is `fade1` with `time red green blue cover ease`. After a view's ease comes the thing it looks at, then `@` and the thing it moves with. A script can start it and wait for it: `sys.trigger( $cut_a ); sys.waitFor( $cut_a );`

> A cutscene with no views doesn't take the player's view: it's a list of things that happen in time while they play on.
