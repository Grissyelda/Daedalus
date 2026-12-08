@order 8
@alias cards/triggerzone trigger triggers area
# Trigger zones

A trigger zone is an invisible box that notices the player. When the player walks into it, it sets off what it's linked to: a mover moves, a door opens, a light switches, a speaker plays.

## Add one

In the **Logic** tab, click **Trigger zone**. A box appears in the middle of the view, shown in see-through amber so you can see what it covers. Move and size it like any brush. (Select brushes first to turn those into a trigger zone instead.)

The amber shows only in the editor; the player never sees it. **View > Trigger zones** hides it.

## The Trigger zone card

- **Pick what it sets off...**: then click the thing in the view. Each one it sets off is listed; click a name to go to it, or the cross to stop setting it off.
- **Only the first time**: goes off once and never again, like a scare. Otherwise it goes off each time the player walks in.
- **Anything sets it off**: monsters and moving things set it off too, not only the player.

> At **Understand** and above, **Waits before setting off** adds a delay, and **Ready again after** sets how soon it can go off again.
