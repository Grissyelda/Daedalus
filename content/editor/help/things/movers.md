@order 9
@alias cards/mover mover platform lift daedalus_mover idMover elevator
# Movers

A mover is a brush that moves when something sets it off: a platform, a lift, a gate, a wall that slides away. Unlike a [door](things/doors), it doesn't open by itself when the player comes near.

## Add one

In the **Logic** tab, click **Mover** to add a flat platform in the middle of the view, or select brushes first to turn them into one. Then link something to it: a [trigger zone](things/trigger-zones) or a [button](things/buttons), from their own card.

## The Mover card

- **Moves**: up, down, or along the floor.
- **How far**: the distance it moves, whatever its size.
- **Takes**: how long the move takes.
- **Each time it's set off**: **Goes to the other end** moves it there and leaves it, so setting it off again brings it back. **Goes, then comes back** returns it by itself after **Comes back after**.

Its own [When/Do card](things/rules) says what happens **when it gets to the other end**: a lift arriving can open a door or show words.
