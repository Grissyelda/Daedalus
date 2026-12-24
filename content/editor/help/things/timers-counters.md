@order 12
@alias cards/timer cards/counter timer counter trigger_timer trigger_count idTrigger_Timer idTrigger_Count
# Timers and counters

Both are in the **Logic** tab. They're invisible in the game, like trigger zones.

## Timer

Goes off every few seconds and does what its [When/Do card](things/rules) says: a light that flickers, a hazard that pulses, a spawn every half minute.

- **Every**: the seconds between goes.
- **Starts when the level starts**, or waits until a rule sets it off. Setting a timer off turns it on, or off again.

> At **Understand**: **More or less** varies each wait, and **First time after** delays the first go.

## Counter

Counts each time a rule sets it off, and goes off at its number: three monsters dead, five switches pressed. Give each of the things it counts a line: **Set off** the counter.

- **Goes off at**: the number.

> At **Understand**: **Counts again afterwards** makes it go off at every so many.
