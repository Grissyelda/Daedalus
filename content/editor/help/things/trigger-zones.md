@order 8
@alias cards/triggerzone trigger triggers area trigger_multiple idTrigger_Multi idTrigger_Once zone
# Trigger zones

A trigger zone is an invisible box that notices the player. When the player walks into it, it sets off what it's linked to: a mover moves, a door opens, a light switches, a speaker plays.

## Add one

In the **Logic** tab, click **Trigger zone**. A box appears in the middle of the view, shown in see-through amber so you can see what it covers. Move and size it like any brush. (Select brushes first to turn those into a trigger zone instead.)

The amber shows only in the editor; the player never sees it. **View > Trigger zones** hides it.

## What it does

Its [When/Do card](things/rules) says what happens when the player walks in: set off a mover, hide a wall, show words, play a sound...

## The Trigger zone card

- **Only the first time**: goes off once and never again, like a scare. Otherwise it goes off each time the player walks in.

> At **Understand** and above: **Anything sets it off** (monsters and moving things too, not only the player); **Only if the player has** an item, and whether it **takes it from them**; **Random extra wait**; **Waits before setting off**; and **Ready again after**, how soon it can go off again.
