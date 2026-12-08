@lesson
@order 5
# Make things happen

A lift the player calls with a button, and words that greet them on the way. No script: each thing that notices something has a **When / Do** card, and you pick what it does. See [When / Do](cards/rules) for every When and Do.

- [ ] **Make a Mover.** In the **Logic** tab, click **Mover**. It's a lift: set off, it goes up and stops; set off again, it comes back down. {check: thing.made:daedalus_mover} {show: daedalus_mover}
- [ ] **Make a Button.** Click **Button** in the same tab, then move it next to the lift. {check: thing.made:daedalus_button} {show: daedalus_button}
- [ ] **The button sets off the lift.** With the Button selected, open **Do...** on its When / Do card, choose **Set off...**, then click the lift in the view. {check: rule.added:setoff} {show: rules_add}
- [ ] **Make a Trigger zone.** Click **Trigger zone**, and move the amber box to where the player walks in. {check: thing.made:trigger_multiple} {show: trigger_multiple}
- [ ] **Words on screen.** With the Trigger zone selected, choose **Show words** under **Do...** and type what they say. {check: rule.added:message} {show: rules_add}
- [ ] **Not straight away.** Drag **after** on that line to 2 seconds. {check: did:Change rule}
- [ ] **Try it.** Press **Play**, walk into the zone, then click the button. {check: play.start} {show: play}

> One card can Do as many things as you like: open a door, hide a wall, play a sound, give the player a key. Each line can wait, or happen only the 2nd or 3rd time.

> Switch to **Understand** ([the depth switch](basics/depth), next to the menus) and the cards show more: **Set off by** says what acts on a thing, and trigger zones get conditions. **Control** shows the lines as saved, and what they build into.
