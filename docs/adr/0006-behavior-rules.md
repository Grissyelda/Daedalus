# 0006 Behavior: rules live on things as keys; cards and graphs are two views of them; script is made from them

Status: Accepted
Date: 2026-12-07

## Context

Phase 3 gives levels behavior. The guiding principle (easy to start, deep to master, after Dreams and Project Spark) layers it:

- **When/Do cards** at Create: "When the player walks in, Do open the door".
- **Graphs** at Understand: the same rule as boxes and wires, with conditions, timers and counts.
- **Doom Script** at Control: the text the game runs, and text the user writes.

Three views of one behavior can drift apart unless one of them is the source and the others are made from it. The project's rules apply: one canonical representation, the editor is never needed to run a game, and every change is undoable.

What the engine already gives us (read in neo/d3xp):

- **Senses.** Triggers (trigger_multiple, trigger_once and the others), with a `call` key that runs a script function.
- **Events that set off links.** Monsters set off their targets when they die (AI.cpp). Items do it when picked up, movers when they finish, and moveables when they break or are hit.
- **Actions.** About 30 target_* entities: show, remove, damage, give, end the level, fade lights, lock doors, set keys, call object functions, tips, checkpoints and more. Doors, lights and movers act when set off.
- **Script.** The script VM with map scripts (maps/<level>.script). Script can't be recompiled into a running game, and saves store script threads by function.
- **Debugger.** The script debugger server is commented out in this engine. dhewm3 has a working GPL one.
- **DOOM 3's own levels** use all of these: target chains, `call` keys and hand-written map scripts. A3 (Links) already shows and edits the target keys.

Daedalus projects of their own have only five kinds of thing today: worldspawn, player start, light, static, door, plus env_probe and pieces. There are no triggers, buttons, movers, speakers or pickups yet.

## Decision

1. **A rule is stored on the thing it belongs to, as keys in the level.**
   - A rule that is exactly a native link, like a trigger whose target is door2, is stored as that native key and nothing else. There's only ever one copy.
   - Every other rule is stored in keys named `rule1`, `rule2` and so on. Each holds one line of a small, readable rule language: a When, optional Ifs, and a list of Dos.
   - Rules for the whole level ("When the level starts") go on worldspawn.
   - Because rules are keys:
     - undo (0003) covers them;
     - pieces carry them, rename them and track overrides (0001);
     - copy and paste and live-edit snapshots work unchanged;
     - Problems can check every name a rule uses.

2. **Cards and graphs are two views of the same rule.**
   - A card is a graph with one When, a column of Ifs and a column of Dos.
   - A rule that a card can't show (branches, loops, variables) appears at Create as one card that reads "Does more: open the graph", with a sentence the editor writes ("When the player walks in, 3 steps").
   - Editing either view rewrites the same key.

3. **The game runs plain DOOM 3 machinery, made from the rules when the level is built.**
   - A rule stored in `ruleN` keys that DOOM 3 can still do natively becomes hidden helper entities at build time. For example, "After 2 s, fade the lights" becomes a target_lightfadeout with a delay. Such levels play with no Daedalus code at all, in any DOOM 3-family game.
   - Everything else becomes Doom Script in maps/<level>.rules.script, a file the build writes and the user never edits. The level's own script includes it.
   - Helper entities carry a `rule_owner` key. Like pieces' expanded copies (0001), they are written into the saved .map so the game finds them, hidden in the editor, and remade from the rules on every save.
   - The editor is never needed to play.

4. **Script the user writes is theirs and is never rewritten.**
   - A Do can be "Run my script: `function`", picked from the project's own .script files.
   - "Turn into script" (at Control) is the way out: it copies a rule's generated script into the user's own file, then replaces the rule with one card that runs it. It is one-way and undoable.
   - Script is never parsed back into a graph.

5. **Existing behavior shows as cards.**
   - Target links, `call` keys and trigger settings in any level, DOOM 3's included, are read as rules. A trigger with `target door2` shows as "When the player walks in, Set off door2".
   - Editing such a card writes the same native keys back, so DOOM 3's levels stay DOOM 3's.
   - The Links card stays at Understand as the raw view of these keys.
   - Hand-written map script functions show as "Runs script `map_x::fn`" and open in the script view.

6. **Depth.**
   - **Create:** cards only, in plain words, picked from short lists. No variables or numbers beyond "after N seconds" and "the Nth time".
   - **Understand:** the graph, with Ifs, timers, counters, "only once", and which thing sets it off.
   - **Control:** the generated script (read-only), the user's own script files and the raw keys.

7. **Testing and finding out why.**
   - When rules are made, each one gets a line that writes to the play log ("10.2 s: Area1 saw the player, so door2 opened"), on while playing from the editor.
   - The log is the first part of "Why did that happen?".
   - The script debugger is ported from dhewm3 (GPL) later in Phase 3.

8. **Live edits.** A rule changed while paused can't go into the running game, because script isn't recompiled live. It shows as "Next time you play" or "Rebuilds when you resume" (M4), like a brush change.

## Consequences

- Rules travel with pieces and through undo for free, and DOOM 3's own logic becomes visible and editable as cards. Simple levels need no script at all.
- The rule language and its mapping onto DOOM 3 machinery have to be designed, versioned and tested. Each When and each Do needs a native form or a script form, a help line and a test.
- Rules made into native keys and helpers make the built level differ from the .map. Play logs and Problems must name the rule, not the helper.
- Rules don't round-trip from hand-written script. Anything turned into script stays script.
- Generated function names must stay stable between builds, or saves made before a rebuild break. Versioned saves come in Phase 4.
- Quake 4 and Prey levels get card views of their target links (G6) but no generated script in the first version: their script dialects differ.
- A node-graph widget comes in as a third-party library (imnodes or imgui-node-editor, both MIT), added to third_party.json.
- Own projects need the things rules act on: areas, buttons, movers, speakers and pickups. These come in with Phase 3 as the first kit entities, as Daedalus defs written from scratch.

## First rule vocabulary (proposed; plain words at Create)

| When | Native form | Script form |
|---|---|---|
| The player walks into (area) | trigger_multiple / trigger_once | trigger `call` |
| The player presses (button, screen) | trigger_multiple with a use key, gui handler | call |
| (thing) is set off | its targets | object function |
| (monster) dies | its targets on death | |
| (item) is picked up | its targets | |
| (door, mover) finishes moving | its targets | |
| (thing) is hit or breaks | moveable targets, damage | |
| The level starts | | main() |
| After N seconds (Understand) | target with wait / delay | sys.wait |

| Do | Native form |
|---|---|
| Open or close, turn on or off (door, light, mover, speaker) | target (set off) |
| Show or hide (thing) | target_show / target_remove |
| Play a sound | speaker target |
| Show a message | target_tip, later a HUD line (the HUD comes with the GUI editor) |
| Give the player (item, health) | target_give |
| Hurt (thing) | target_damage |
| Lock or unlock (door) | target_lockdoor |
| Fade lights | target_lightfadein / out |
| Save a checkpoint | target_checkpoint |
| Go to (level), end the level | target_endlevel |
| Run my script (Control) | target_callobjectfunction / call |

## Settled with the decision

- **Where rules live:** on either side. You write a rule from either thing, both cards show it, and it's stored on the sensor.
- **The first kit, in Phase 3:** Area, Button, Mover, and Speaker with sounds brought in by dropping a .wav or .ogg.
- **Pieces:** anything a piece's rule names outside the piece becomes a "Pick..." line on each copy's card.
- **The GUI editor makes .gui,** DOOM 3's own format, for the HUD, menus and screens in the world.
