@order 13
@alias frames footstep footsteps playhead animator frame-command editorAnim
# The Animation panel

Plays what a character or another animated model can do, right in the level, and puts sounds and other events on its frames. Open it with the button on a thing's [Animation card](things/animation), or from the **Window** menu.

## Watching

Click an animation on the left and it plays on the thing in the level. **Pause**, or drag along the bar to look at any moment. **Stop** puts the thing back as it stands.

Select another animated thing, and the panel follows.

## Something happens here

A foot lands, a hand hits the table. To give that moment a sound:

1. Drag along the bar to the frame where it happens.
2. Press **Something happens here**.
3. Pick what: **Play a sound**, or **Footstep**. Then **Add**.

Each event is a mark on the bar and a line below it. Change its frame or what it does on its line; the bin takes it away. `Ctrl+Z` takes back any of it.

A **Footstep** plays the sound picked on the thing's card, beside **Footsteps**, so a wooden and a metal character can share one walk.

> Events belong to the animation. Everything that uses it has them, in every level.

## Deeper

> At **Understand**: left and right footsteps, setting off a thing in the level, effects, changing its skin, and what a monster's attacks need: when **Attack begins** and **Attack ends**, **Hit up close**, **Fire from** a bone. The panel says which definition the events are in, and who shares them.

> At **Control**: running a script function on a frame, the other sound channels, and **In DOOM 3's words**, a frame command as DOOM 3's own definitions write them. If the game can't read one, nothing changes and the panel says so.

Changing one of DOOM 3's own animations makes a copy of its definition in your project. DOOM 3's files stay as they are.
