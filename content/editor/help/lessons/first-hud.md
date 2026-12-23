@lesson
@order 7
# Your first HUD

The HUD is what's drawn over the game: health, armour, ammo. You'll make one, add a stamina bar of your own, see it as the player would on a Steam Deck, then play with it. See [the GUI panel](panels/gui) for everything it can do.

- [ ] **Open the GUI panel.** It's in the **View** menu. {check: gui.open}
- [ ] **Make a HUD.** Click **New**, pick **HUD**, then **Make it the level's HUD**. It works straight away: Play draws it over the game, and the game fills in its bars. {check: gui.new:hud} {show: gui/gui:new}
- [ ] **Add a bar.** Click **Bar** under the toolbar. It lands in the middle of the screen; drag it to a corner. {check: gui.stamp:bar} {show: gui/gui:stamp:bar}
- [ ] **Make it follow the game.** With the bar picked, open **Follow a game value** in its settings, choose **It fills with a value (a bar)**, then pick **Stamina** as the value. {check: gui.bind} {show: gui/gui:bind}
- [ ] **See it low.** Open **Pretend values** at the top of the list on the left, and set **Stamina** to 20. The bar shows a fifth full, as it would in the game. {check: gui.pretend} {show: gui/gui:pretend}
- [ ] **On a Steam Deck.** Pick **16:10, Steam Deck** in the list beside **Snap**. The canvas shows the HUD as the game lays it out on that screen: the ammo stays at the right edge. {check: gui.screen:16:10} {show: gui/gui:screen}
- [ ] **Save it.** Click **Save**. {check: gui.saved} {show: gui/gui:save}
- [ ] **Play.** Press **Play** and sprint about: the stamina bar empties as you run and fills again as you rest. {check: play.start} {show: play}

> **Problems** at the top of the list says when something would trouble a player: text too small to read on a TV, a bar nobody fills, a window off the screen.

> Switch to **Understand** ([the depth switch](basics/depth)) and **Follows the game** shows what each bar writes, the engine's own expression, which DOOM 3 reads too. At **Control** the **Code** button shows the whole file beside the canvas.
