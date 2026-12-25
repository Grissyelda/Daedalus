@lesson
@order 11
# A figure that waves

A wooden figure stands in your level. When the player comes near, it waves. See [Characters that move](things/animation).

- [ ] **Bring in the practice figure.** In the **Kits** tab, click **Bring in**, then **Practice figure**. {check: model.placed} {show: kits/importmodel}
- [ ] **Watch it walk.** On its Animation card, press the button with its animations, and click **walk** in the panel. {check: animation.played} {show: animation_open}
- [ ] **Give the walk a footstep.** Drag along the bar to where a foot lands, press **Something happens here**, pick **Footstep** and **Add**. {check: animation.event} {show: animation_add}
- [ ] **Make a trigger zone.** In the **Logic** tab, add a **Trigger zone** in front of the figure. {check: thing.made:trigger_multiple} {show: trigger_multiple}
- [ ] **Have it wave.** On the zone's When / Do card, choose **Play animation of...**, click the figure, and pick **wave**. {check: rule.added:animate} {show: rules_add}
- [ ] **Play.** Press **Play** and walk up to it. {check: play.start} {show: play}

> Then try **When its animation ends** on the figure's own card: a door that opens once it has waved.
