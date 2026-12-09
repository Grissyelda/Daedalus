@order 10
@alias script scripts scripting doom script code function functions main namespace compile error events sys
# Script

The **Script** panel (in the View menu) is the level's own **Doom Script**, the language DOOM 3's levels are written in. Cards and graphs do most things without it. A script is for what they can't: a cutscene with a camera, a sequence that waits for a door to stop, sums, or anything DOOM 3's own scripts do.

You can read it at **Understand**. Writing it is at **Control**.

## The level's script

- Each level has one script of its own, `maps/<level>.script`, beside the level. **Start the level's script** makes one from a template, ready to write in.
- It keeps to the level's own **namespace**, `map_<level>`, so its names don't clash with another level's.
- The game runs **main()** when the level starts.
- Daedalus never changes this file: it's yours, as plain Doom Script that DOOM 3 reads as it is.
- The rules script that saving makes from your graphs opens beside it (the logic button), read-only.

## Writing

- Type as in any code editor. Tab and Shift+Tab indent a block, `Ctrl+/` turns lines into comments and back, `Ctrl+D` copies a line, `Alt`+arrows move lines up and down.
- `Ctrl+Z` undoes and `Ctrl+Y` redoes, `Ctrl+F` finds, `Ctrl+H` replaces, `F3` finds the next, and `Ctrl+G` goes to a line.
- As you type, a list offers what could come next: after `sys.` the game's events, after `$` the level's things by name, and your own functions. `Ctrl+Space` brings it up. Up and down arrows pick, and `Enter` or `Tab` puts it in.
- Hover over an event to see what it takes, and what it does for the ones used most.
- The outline on the left lists the namespaces, functions and globals. Click one to go there.

## Checking

- **Save** (`Ctrl+S` in the panel) saves the script, then the game's own compiler reads it. **Check** reads it without saving.
- A mistake shows with a red line and a red dot on its line, the words in the bar at the top, and a row in **Problems**. Click either to go there.
- Checking happens while nothing is playing. While you play, the game already has the level's script.

## Cards and script

- A card's **Run my script** Do picks from the level script's functions (the ones that take nothing). **New function** in the same list makes one in the level's namespace and opens it, ready to write.
- A card or graph that runs a function the script doesn't have is a problem, with **Make it** to start one.
- The button beside the function opens the script there.

## A few events

- `sys.wait( 2 );` waits 2 seconds. `sys.waitFor( $door );` waits until a door or mover stops.
- `sys.trigger( $door );` sets a thing off, as a trigger zone would.
- `$lamp.hide();` and `$lamp.show();` hide and show a thing. `$light.Off();` switches a light off.
- `$lift.moveTo( $top );` moves a mover to a thing's place. `$lift.time( 3 );` before it makes the move take 3 seconds.
- `sys.fadeOut( '0 0 0', 2 );` fades the screen to black. `sys.setCamera( $camera );` looks through a camera, and `sys.firstPerson();` comes back.
- `sys.println( "words" );` writes in the console, handy to see what ran.
