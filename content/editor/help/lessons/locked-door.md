@lesson
@order 6
# A locked door and its key

The oldest puzzle there is: a door that won't open until the player has found the key. Do it in a level with a doorway in a wall. See [Doors](things/doors) and [Pickups](things/pickups).

- [ ] **Draw the door.** Pick **Draw** (`B`), drag a thin footprint across the doorway, let go, and click when it's as high as the opening. {check: shape.added} {show: build/Draw}
- [ ] **Make it a door.** With it selected, press **Door** under **Turn into** in the Inspector. The violet arrow shows where it slides. {check: did:Make func_door}
- [ ] **A key.** In the **Kits** tab, under **Pickups**, click **Key**, and move it somewhere the player has to look for it. {check: thing.made:daedalus_key} {show: tab:Kits}
- [ ] **The door asks for it.** Select the door, and on its Door card choose the key under **Opens for**. {check: did:Needs a key}
- [ ] **Say so.** On the key's When / Do card, choose **Show words**, and type "This must open something". {check: rule.added:message} {show: rules_add}
- [ ] **Try it.** Press **Play**. Walk up to the door first: it stays shut. Then find the key. {check: play.start} {show: play}

> More than one key? Give each its own name and colour on its card. A [trigger zone](things/trigger-zones) can ask for a key too.
