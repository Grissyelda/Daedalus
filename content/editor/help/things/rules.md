@order 11
@alias cards/rules rules when do
# When / Do

Things that notice something have a **When / Do** card. The When is what they notice; each line under it is one thing to Do.

![A trigger zone is selected: its card on the right sets off a mover, then shows words. The yellow arrow goes to the mover.](pictures/when_do.jpg)

| Thing | When |
|---|---|
| [Trigger zone](things/trigger-zones) | the player walks in |
| [Button](things/buttons) | it's pressed |
| Player start | the level starts |
| [Timer](things/timers-counters) | every few seconds |
| [Counter](things/timers-counters) | it's been set off so many times |
| [Mover](things/movers) | it gets to the other end |
| Door | it opens |
| [Pickups](things/pickups) | it's picked up |
| [Cutscene](panels/cutscene) | it starts |
| Things with [animations](things/animation) | its animation ends |
| Monsters, breakables (DOOM 3's) | it dies, is destroyed |

## Adding a line

Click **Do...** and pick what to do. If it's done to a thing, click that thing in the view.

- **Set off**: a mover moves, a door opens or closes, a light switches, a speaker plays, a timer starts or stops, a counter counts.
- **Hide** takes a thing out of sight, and nothing bumps into it. **Show** brings it back, as often as you like: a wall that opens and closes, a light that comes and goes. For something that only appears later, the Show line offers **Hide it at the start**.
- **Play animation of** a thing whose model [has some](things/animation): it waves once and goes back to what it did, or keeps on, **over and over**.
- **Lock**, **Unlock** a door.
- **Play a sound** you brought in, where this thing is.
- **Show words** at the bottom of the screen.
- **Send the player to** where a thing is.
- **Hurt the player** a little, a lot, or to death.
- **Give the player** health, armor, or a [key](things/pickups) by its name.
- **Give an objective** and **Objective done**: what the player should do next, kept on [their PDA](things/pdas).
- **Save a checkpoint**, so dying starts from here.
- **Go to level**: ends this level and starts another. **The next level** is whichever comes after this one in [your game](basics/levels-and-projects); after the last one, the game is over.

Under each line, drag **at once** to wait some seconds first, and **every time** to do it only the 2nd, 3rd... time. Click a name to go to that thing; the cross takes the line away.

**Several things at once**: three monsters each set off one **Counter** of 3; the counter's own When/Do opens the door.

## Going further: the graph

At **Understand**, **Open the graph** on the card shows the same lines as boxes and wires, and lets them do more: choices ("if the player has the red key"), chance, repeats, taking turns, numbers that count, and steps that wait for each other. See [the Graph](panels/graph).

## Seeing them go off

Play the level and the [play log](play/play-log) lists each line as it goes off, with the thing it's on, so you can see why something happened, or why it didn't.

## Deeper

> At **Understand**: **Send a message** to the player's [PDA](things/pdas); **Fade out** and **Fade in** a light; **Change the camera of** a [Screen](things/screens); a **Set off by** card on every thing, listing the lines that act on it; and more on trigger zones (who sets them off, what the player must carry, random waits), timers and counters.

> At **Control**: each line as it's saved in the level, to edit by hand, and what saving builds from it (DOOM 3's own target_ and trigger_ helpers). **Change a setting** of a thing while the game runs, and **Run my script**, a function from the level's script.

The game runs all of it as plain DOOM 3 machinery: a level with rules plays without the editor.
