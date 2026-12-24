@order 13
@alias cards/key pickups health armor key keys daedalus_health daedalus_armor daedalus_key idItem idItemPowerup
# Pickups

Health packs, armor and keys are in **Kits > Pickups**. The player picks one up by walking over it.

- **Health pack** heals the player; **Armor** takes some of the hurt.
- **Key**: the player carries it once picked up. Its card sets its **Name** and **Colour**.
- **PDA**: messages and audio logs somebody left. See [PDAs](things/pdas).

## Keys and what they open

- A door's card: **Opens for** picks one of the level's keys. Only a player carrying it gets through.
- A trigger zone's card: **Goes off for** does the same.
- On any When/Do card, **Give the player** gives health, armor or a key by its name: a reward for a puzzle.

Pickups have a When/Do card too: **When it's picked up**, show words, open a door, start a timer...

> At **Understand**, a trigger zone can ask for any item by typing its name (DOOM 3's key cards too) and can take it from the player.
