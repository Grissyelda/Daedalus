@order 8
@alias cards/triggerzone trigger triggers area
# Trigger zones

A trigger zone is an invisible box that notices the player. When the player walks into it, it sets off what it's linked to: a mover moves, a door opens, a light switches, a speaker plays.

## Add one

In the **Logic** tab, click **Trigger zone**. A box appears in the middle of the view, shown in see-through amber so you can see what it covers. Move and size it like any brush. (Select brushes first to turn those into a trigger zone instead.)

The amber shows only in the editor; the player never sees it. **View > Trigger zones** hides it.

## The Trigger zone card

- **Do...**: what happens when it goes off. Pick what to do, then click the thing in the view:
  - **Set off**: a mover moves, a door opens or closes, a light switches, a speaker plays.
  - **Hide** takes a thing out of the level; **Show** brings back one that starts hidden.
  - **Lock** and **Unlock** a door; **Fade out** and **Fade in** a light.

  Each line can wait first: drag **at once** to wait some seconds. Click a name to go to it, or the cross to take the line away. Change what a line does from its list.
- **Only the first time**: goes off once and never again, like a scare. Otherwise it goes off each time the player walks in.
- **Anything sets it off**: monsters and moving things set it off too, not only the player.

> At **Understand** and above, **Waits before setting off** adds a delay, and **Ready again after** sets how soon it can go off again.
