@lesson
@order 9
# Your first cutscene

The level opens on a camera gliding through it, with words on the screen, and then the player takes over. See [Cutscenes](panels/cutscene) for everything they can do.

![The green line is the camera's way, with a frame at each view. Below, the panel has a row for the camera and one for the words.](pictures/cutscene.jpg)

- [ ] **Make a Cutscene.** In the **Logic** tab, click **Cutscene**. Its panel opens at the bottom. {check: thing.made:daedalus_cutscene} {show: daedalus_cutscene}
- [ ] **The first view.** Fly to where the film should start: hold the right mouse button and use `W` `A` `S` `D`. Then press **Add this view**. {check: cutscene.view:1} {show: cutscene_add}
- [ ] **The second view.** Fly somewhere else and press it again. The green line is the camera's way. {check: cutscene.view:2} {show: cutscene_add}
- [ ] **Words, a second in.** Click at **1s** on the panel, then choose **Show words** under **Do...** on the cutscene's When / Do card. {check: rule.added:message} {show: rules_add}
- [ ] **Set it off.** Pick the **Player start**, choose **Set off...** on its card, and click the cutscene in the view. {check: rule.added:setoff} {show: rules_add}
- [ ] **Play.** Press **Play** and watch. `Esc` skips it. {check: play.start} {show: play}

> [A cutscene where things move](lessons/cutscene-things) goes on from here: lights, fades and a camera that follows something.

> Not smooth enough by hand? **Record** turns your own flight into the camera's.
