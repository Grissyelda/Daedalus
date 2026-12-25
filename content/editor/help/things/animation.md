@order 45
@alias cards/animation animation animations character animated idAnimated walk wave idle skeleton rig bones func_animate target_daedalus_animate
# Characters that move

A model made with animations (walking, waving, a machine that turns) can play them in your level.

## Getting one

- **Bring in a .glb or .gltf file** that has animations, from Blender, an asset store or anywhere else. See [Models](things/models).
- No character of your own yet? **Kits > Bring in > Practice figure** adds a wooden one that stands, walks, waves and nods. It's yours to use.

It stands the way its idle animation does, if it has one.

![The practice figure waving. Its card is on the right, the Animation panel below.](pictures/animation.jpg)

## What it does

On its **Animation** card:

- **At the start**: what it does over and over from when the level starts. **Stands still** is nothing at all.
- **When set off**: what it does once when something sets it off, such as a button or a [trigger zone](things/trigger-zones). Then it goes back to what it did.
- **Blocks the way**: whether the player bumps into it. The box is around how it stands at first, and stays there while it moves.
- **Footsteps**: their sound, once its walk has some. See [the Animation panel](panels/animation).

For more than one, use rules. Any [When / Do](things/rules) card has **Play animation of**: pick the thing and what it plays, once or **over and over**. And its own card has **When its animation ends**, so things can follow each other: it waves, and when that ends the door opens.

> An animation plays on the spot: a walk walks in place. To take it somewhere, have it [ride on](cards/links) a [mover](things/movers), or move it in a [cutscene](panels/cutscene).

DOOM 3's characters have animations too, and the same rule plays them. A monster plays one and goes back to what it was doing.

## What is tidied when it comes in

Programs write skeletons in many ways, and the game reads one. Daedalus makes it that one:

- Animations get plain names you can type: `Armature|Walk Cycle` becomes `walk_cycle`.
- Their movement is written again at 24 frames a second.
- Each point of the model follows at most four bones.
- It's turned to look the way the thing's arrow points. If yours looks another way, use **Turn** on its Model card.

Save the file again and all of it follows, as with any model. If its bones have changed while you're playing, that waits until you stop.

What can't be brought along is a note in [Problems](panels/problems): shape keys (faces that change shape), and bones that grow or shrink.

> At **Control**, `def/animated_<name>.def` in your project is what the game reads: a model definition, as DOOM 3's characters have, and a thing that uses it. Bringing the model in again keeps the events you put on its frames. A script can play one with `sys.trigger` on a thing whose **When set off** has it.
