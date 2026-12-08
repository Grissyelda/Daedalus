@order 4
# The play log

When you play from the editor, the **Play log** says what went off, and why. Each line has the time since the level began, the thing it's about and what happened.

## What it says

- **A rule going off:** "zone_a: Hide crate1". The thing is the one the rule is on.
- **A rule with a wait:** "zone_a: Hide crate1 in 2 s", then "zone_a: Hide crate1" when the wait is over.
- **A rule for the Nth time:** "zone_a: Show words: 'Well done': 1 of 3 times" each time before the Nth, then the rule itself.
- **A thing setting off another:** "button_a: Set off door_a". This covers DOOM 3's own links too.
- **Something that didn't happen:** "zone_a: Didn't go off: needs Red key" when a trigger zone is only for a player with a key, and "door_a: Stayed shut: needs Red key" for a door.

The same line again within a few seconds is shown once, so standing in a trigger zone doesn't fill the log.

## While you play

The newest lines show at the bottom left for a few seconds. Untick **Show while playing** in the Play log to turn that off.

## When you pause or stop

Press `Esc` and the Play log comes forward next to Problems, with everything from this time you played. Click a thing's name to select it and look at it, then change its rules in the Inspector. The log stays after you stop, until you play again. **Clear** empties it.

## Finding out why

- Something happened that you didn't expect? Find its line and see which thing's rule did it.
- Something didn't happen? Look for the thing that should have set it off. If it isn't in the log, it never went off: check its When, and whether the player reached it. If it says "Didn't go off", the player was missing what it needs.

For the rules themselves, see [When / Do](things/rules).
