@order 8
@alias graph graphs nodes node wires wire logic flow chance repeat numbers variables branch
# Graph

The **Graph** (in the View menu, at **Understand**) shows a thing's rules as boxes and wires. It's the same rules as its When / Do card, and more: choices, chance, repeats, numbers and steps that wait for each other. Pick a trigger zone, a button, a timer or anything else that notices, and its graph shows. The card's **Open the graph** does the same.

## Reading it

- The orange box on the left is the **When**: what the thing notices, such as "When the player walks in".
- Everything wired from it happens when it goes off, from left to right.
- Grey boxes further left are the things that **set this one off**. Click one to open its graph.
- A box with a yellow mark has a problem: hover over it to see what. Problems lists the same.
- While you **Play**, each box glows as it goes off, so you can watch the rules run.

## Wiring

- Drag from a box's right edge to another box to wire them. Let go on empty canvas to add a box there, already wired.
- Boxes with two ways out have them on the right: **Yes** and **No**, or **Each** and **Done**.
- Drag a wire off a box's left edge to move it to another box, or let go on empty canvas to take it away.
- Click a wire and press `Delete` to take it away, or `Alt`+click it.

## The boxes

- **Do:** every Do from the cards, such as Hide, Show, Play a sound or Show words. Anything wired after a Do happens at the same moment.
- **Wait:** some seconds, or a random time between two.
- **Only the Nth time:** goes on only the 2nd, 3rd... time it's reached, or every Nth time.
- **Only the first time:** goes on once, and never again.
- **When all have happened:** waits for everything wired into it, in any order. "When all three monsters are dead" is this box.
- **Repeat:** goes the **Each** way a number of times with a wait between, then the **Done** way.
- **Take turns:** goes the next way each time: the first, then the second, then the first again.
- **Pick one at random:** goes one of its ways, picked at random.
- **If the player has:** the **Yes** way if the player has an item, such as a key card, and the **No** way if not.
- **A chance of:** the **Yes** way that often in a hundred.
- **If a number:** compares one of the level's numbers, such as "keys_found is at least 3".
- **Set a number** and **Add to a number:** change one of the level's numbers. Make numbers in the details on the right, with nothing picked.
- **Note:** words on the canvas, for you.

## Moving around

- Scroll to zoom. Drag with the middle or right mouse button, or hold `Space` and drag, to move the canvas.
- Click a box to pick it, `Ctrl`+click to pick more, or drag on empty canvas to pick a box of them. Drag them to move them.
- `Ctrl`+`C`, `Ctrl`+`V` and `Ctrl`+`D` copy, paste and duplicate. Paste works on another thing's graph too.
- `F` fits the graph (or what's picked) in the panel. **Tidy** lays every box out in columns.
- Every change is one step of `Ctrl`+`Z`.

## The whole level

**Whole level** at the top shows every thing with rules, wired to the things it acts on. It's the level's logic at a glance. Double-click a thing to open its graph.

## How it's kept

The card and the graph are two views of the same rules, kept on the thing. A line the card can show stays a card line. Anything more becomes a graph box, and the card says "Does more than a card shows" with a button to open the graph.

Saving makes the level's rules into plain DOOM 3 machinery wherever DOOM 3 can do it: waits, counts and "only if the player has" are DOOM 3's own triggers. Chance, repeats, turns and numbers need script: saving writes that into the level's rules script for you.

## Deeper

> At **Control**: each box's line as it's saved, and what saving makes of it. The **Rules script** button in the toolbar shows the script, read-only. Your own script goes in the level's .script file, which is never changed for you.
