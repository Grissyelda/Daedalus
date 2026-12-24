@lesson
@order 7
@next lessons/first-hud
# Choices and chance

A trigger zone that sometimes says "Lucky!" and sometimes not, and counts how often the player has tried. The **Graph** shows a thing's rules as boxes and wires, and lets them choose. See [the Graph](panels/graph) for every box.

- [ ] **Make a Trigger zone.** In the **Logic** tab, click **Trigger zone**, and move the amber box to where the player walks in. {check: thing.made:trigger_multiple} {show: trigger_multiple}
- [ ] **Open its graph.** Switch to **Understand** with [the depth switch](basics/depth), then click **Open the graph** on the zone's When / Do card. {check: graph.open} {show: graph_open}
- [ ] **A chance.** Drag from the right edge of the orange **When** box to empty canvas, and choose **A chance of**. It goes the **Yes** way half the time. {check: did:Add A chance of} {show: graph_canvas}
- [ ] **When it says yes.** Drag from **Yes** to empty canvas and choose **Show words**. Type "Lucky!" in the details on the right. {check: did:Add Show words} {show: graph_canvas}
- [ ] **Count the tries.** In the details, with nothing picked, add a number called "tries". Then drag from the **When** again and choose **Add to a number**. {check: did:Add Add to a number} {show: graph_canvas}
- [ ] **Try it.** Press **Play** and walk in and out of the zone a few times. Each box glows as it goes off. {check: play.start} {show: play}

> Drag from **No** to say something else when it's not your lucky day. **If a number** can check the tries: "if tries is at least 3", then open a door.

> The card for the zone now says it **does more than a card shows**. The card and the graph are the same rules: a line a card can show stays a card line.
