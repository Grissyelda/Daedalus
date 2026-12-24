@lesson
@order 10
# A cutscene where things move

The camera follows a platform as it rises, a light turns red, and the picture fades to black. Do [Your first cutscene](lessons/first-cutscene) before this one. See [Cutscenes](panels/cutscene) for everything they can do.

- [ ] **Something to move.** In the **Logic** tab, click **Mover**. Any thing in the level will do; a mover is easy to see. {check: thing.made:daedalus_mover} {show: daedalus_mover}
- [ ] **Make a Cutscene.** Click **Cutscene** in the same tab. {check: thing.made:daedalus_cutscene} {show: daedalus_cutscene}
- [ ] **The camera.** Fly to where you can see the mover, and press **Add this view**. {check: cutscene.view:1} {show: cutscene_add}
- [ ] **Move it.** Click at **2s** on the panel, press **Something else**, then **Move a thing**, and pick the mover. Drag it up in the level, and press **Keep it**. {check: cutscene.thing} {show: cutscene_more}
- [ ] **Keep looking at it.** Click the camera's mark on its row, and change **Looks where you did** to the mover. The camera now turns to follow it. {check: did:Look at}
- [ ] **A light.** At **2s** again, choose **Something else**, **Change a light**, and make it red. {check: cutscene.light} {show: cutscene_more}
- [ ] **Fade out.** At **3s**, choose **Something else**, then **Fade to black**. {check: cutscene.fade} {show: cutscene_more}
- [ ] **Watch it.** Press **Try it** on the panel. {check: play.start}

> The mover is still where you put it in the level: what you do in the panel happens only when the cutscene plays. When it's over, things stay where the cutscene left them.

![The orange line is the mover's way, with its box where it stops. The green one is the camera's.](pictures/cutscene_things.jpg)
