@order 11
@alias gui guis hud menu menus screen screens interface windowdef ui user interface pda readable
# GUI

The **GUI** panel (in the View menu) is where HUDs, menus and the screens on walls are made. DOOM 3 calls them GUIs and keeps each one in a `.gui` file under `guis/`. The panel shows a GUI exactly as the game draws it, because the game draws it.

## Making one

- **New** asks what you're making, and each kind works as soon as it's made:
  - **HUD**: health and armour bars and an ammo count, drawn over Play. The game fills them in.
  - **Menu**: two pages, with buttons that show one and hide the other.
  - **Screen**: a title, some words and a button, for a wall.
  - **Readable**: a note or sign, with a heading and words.
  - **PDA**: what `Tab` opens in the game, with the [messages, logs and objectives](things/pdas) the player has. It works as it is; change how it looks.
- Give it a name, then **Make it**. With a level open, a HUD becomes the level's HUD, a PDA the level's PDA, and anything else goes on a **Screen** where the middle of the view points. **Only the file** just makes the `.gui`.
- **Use as the level's HUD** and **Put on a wall** do the same for any GUI you open.
- **One HUD for the whole game:** call it `hud`. A level without a HUD of its own uses `guis/hud.gui`, as DOOM 3 does. The game tells it about pickups, tips, objectives and more by the names DOOM 3 uses (`onNamedEvent itemPickup1`, `gui::itemtext1`).
- **One PDA for the whole game:** call it `pda`. A game with no `guis/pda.gui` uses Daedalus's.
- A **Screen** is also in the Logic tiles. Pick any Screen, Button or DOOM 3 wall panel, and its **Screen** card has **Edit in the GUI panel**.

## Stamping widgets

- The row above the screen holds the widgets: **Text**, **Picture**, **Button**, **Bar**, **List**, **Slider**, **Toggle** and **Model view**.
- Drag one onto the screen to put it there. It goes inside the panel you drop it on, shown by an outline. Or click it to put one in the middle of what's picked.
- Each one is ready to use. A Bar fills with the player's health, Text can show a game value such as `gui::player_health`, and a Toggle flips between Off and On.

## When pressed

- Pick a button and its **When pressed** card lists what it does. **+ Do** adds:
  - **Set off in the level**: the button gets the same When / Do card as everything else in the level. "Open the door", "Hide the crate", "Play a sound". Daedalus keeps these on a small relay in the level, named after the GUI and the button.
  - **Show** or **Hide** a window of this GUI, such as a page or a message.
  - **Play a sound** (Understand), **Run a script function** and a line of gui **Script** (Control).
- The cross takes a Do away.

## Changing it while you play

- Press `Esc` in Play to pause, open the screen's GUI, and change it. Each change is saved and the game shows it at once, on the wall and on the HUD.

## Opening one

- **Open** lists every GUI in your project, and in the game it's made for. Type to find one.
- The middle of the panel is the screen, 640 by 480 the way DOOM 3 measures it, drawn by the game itself.
- On the left is every window in the GUI, inside the one it belongs to. A greyed name is hidden until something shows it. Click one to pick it.

## Moving and resizing

- Click a window on the screen to pick it, and drag it to move it. Drag a corner to resize it.
- **Snap** keeps moves to steps of 8. The arrow keys nudge it by 1, or by 8 with `Shift`.
- A window whose place is worked out while the game runs (it follows something) can't be dragged. The panel says so.
- `Ctrl+Z` undoes and `Ctrl+Y` redoes. `Ctrl+S` or **Save** saves.

## Settings (Understand)

- At **Understand**, the right side lists the picked window's settings: where it is, its colours, its picture, its words. Hover a setting's name to see what it does.
- Type a new value and press `Enter`. **Add a setting** gives it one it doesn't have yet. The cross takes one off.
- **What it does** lists its events: when it's clicked, when time passes, when the game tells it something.

## Your file stays yours

- Daedalus only rewrites what you change. Comments, the order of things, `#define`s and everything it doesn't show stay exactly as they were, so a GUI opened and saved without a change is the same file.
- A DOOM 3 GUI you change is saved in your mod, never over the game's own.
- If part of a file can't be read, the panel says which line, and shows what came before it.

## Wider screens

A GUI is drawn on a screen 480 tall. A GUI made in Daedalus is as wide as the screen it's shown on: 640 at 4:3, 853 at 16:9. Each window says how it follows the extra width, under **On a wider screen** in its settings:

- **Across:** Left (stays where it is, as in DOOM 3), Middle, Right (keeps its distance from the right edge), or Stretch (both edges, so it grows).
- **Down:** Top, Middle, Bottom, or Stretch.
- **Stay inside the safe area** keeps it away from edges a TV may cut off (the game's `hud_titlesafe`).

The templates come set up: the HUD's health sits bottom left and its ammo bottom right; a menu's pages stretch, its titles run across the top and its buttons stay in the middle.

## Rows, columns and grids

A window can place the windows inside it for you. At **Understand**, pick it and choose under **Children**:

- **Free:** each one stays where you put it, as in DOOM 3.
- **Row:** side by side, left to right.
- **Column:** one under another, top to bottom. A menu's buttons come in a column, so a button you stamp in lines up under the others.
- **Grid:** in columns of equal width, filling each row before the next. Set how many **Columns**.

**Gap** is the space between them, and **Padding** the space inside the window's edges. Below those, **Across** or **Down** says where each one sits across the row or column (**Fill** stretches it to fit), and **Along** or **Down** places them together when there's room to spare.

On the screen, a picked row, column or grid shows its places, numbered in order. Drag a window inside one to change its order, or use **Up** and **Down** (**Earlier** and **Later** in a row) in its settings. A window's **Grow** takes a share of the room to spare: give one window 1 and it fills the rest of the row, or give two windows 1 each and they share it. A hidden window leaves no gap.

A row, column or grid follows a wider screen like any window, and places its windows again in the room it then has.

## Hover, pressed, focused

A button should answer the player: lighter when the mouse is over it, darker while it's pressed. Under **When it's** in a window's settings, pick **Hover**, **Pressed**, **Focused** (it has the gamepad's or keyboard's focus) or **Can't press**, then change its colours or text size for that state. The canvas shows the state you pick; **Normal** goes back. A state with changes has a star.

**Fade** sets how long it takes to change between states. **Can't press** shows while the window is turned off; at Understand its noevents can follow a game value, so a Buy button greys out by itself when there's nothing to buy.

The templates' buttons come with hover and pressed looks. States are Daedalus GUI only: a classic file uses onMouseEnter and onMouseExit scripts instead.

## Pretend game values

A HUD shows what the game tells it: health, armor, ammo. In the editor there's no game running, so **Pretend values** at the top of the window list lets you pretend. Every value the GUI reads is listed in plain words; drag **Health** to 10 to see the low-health HUD, or type a message to see how it fits. **Pretend another** adds one the GUI doesn't read yet, or one of your own.

Pretend values are saved with the GUI, for previews only: the game never reads them, and the HUD shows the real values when you play. Press the cross beside one to stop pretending it.

## Following the game

Under **Follows the game** in a window's settings, **Follow a game value** makes it change as the game plays, picked from a list, with nothing to write:

- **Its text shows a value:** the ammo count, health as a number, a message.
- **It fills with a value:** a bar. Pick the value, what it's **out of** (100, or another value such as Most health), and which way it fills: left to right, right to left, bottom up or top down. Its size on the screen is the bar when full; move or resize it as you like and it keeps filling.
- **It's shown when a value is on:** a warning shown only while the clip is low, or when health is below 25.
- **It fades with a value:** its colour, or its picture's, goes see-through as the value drops.

Pretend values shows each one as it would look. Press the cross to stop following: a bar stays full, a window is always shown.

At Understand each shows what it writes: the engine's own expression, such as `"gui::player_health" < 25`, which DOOM 3 reads too, so classic files can follow the game as well. A value written by hand in another way is shown as it is, to change in its settings.

## Animations

**Timeline** under the stamps opens the timeline: animations that move, size, colour, show and hide windows over time, such as a menu sliding in, a warning that pulses or a title that fades up.

1. Under **Animation**, type a name to make one. **Record** turns on.
2. Click the ruler to pick a time, then move, size or colour a window on the canvas or in its settings. Each change is a **key** at that time, and the window itself stays as it was. **Animate (window)...** adds a key for the window picked, as it is now.
3. Drag a key to move it in time. Pick one to choose how it gets there from the key before (**Even**, **Ease in**, **Ease out**, **Ease in and out**, or **Step**, at once), or press **Delete** to take it away. Double-click a row to add a key there.
4. Click or drag on the ruler to see any moment; **Play** plays it on the canvas as the game does.

An animation plays **When it's shown** (a HUD as the level starts, a menu as it opens) or **When told**: a button's **Play an animation**, or the game sending its name. **Loops** starts it again at its end.

Each animation is written as DOOM 3's own GUI script, in a hidden window: classic files can have them, and DOOM 3 plays them.

## Widgets of your own

Made a button, a panel or a whole page you'll want again? Pick it and choose **Make a widget...** at the top of its settings, then give it a name. It joins the stamps under its own name (after the built-in ones), in every GUI of the project: click it, or drag it onto the screen.

Each one you stamp is a **copy** that follows the widget. What you change in a copy, such as its words or what it does when pressed, is its own: its settings say **Changed here**, and **As the widget** gives it back. To change every copy, pick one and choose **Change the widget**: the widget's own file opens. Save it, and each GUI's copies follow it when that GUI is next opened. **Unlink** makes a copy a window of its own again.

A copy's windows are named after it (Quit_Label in a copy called Quit), so each copy's scripts reach its own windows. Widgets are kept in guis/widgets, and only Daedalus GUIs can have them.

## The code view

At Control, **Code** in the toolbar shows the file's text beside the canvas, as the game reads it. The picked window's lines are lit, and clicking a line picks the window it's in. **Edit** (or a double-click) changes the text itself; **Done** (Ctrl+Enter) reads it again, so the canvas, the list and the settings follow. If something can't be read, the code view says which line and why, and Undo takes the change back.

## Other screens

The list beside Snap picks the screen the canvas shows the GUI on: 4:3 (DOOM 3's own 640 x 480), 16:9, 16:10 (the Steam Deck), 21:9 ultrawide, or a TV that cuts off its edges. The game's own GUI code lays it out there, so you see what a player sees: windows anchored right follow the right edge, and windows kept inside the safe area stay clear of the TV's outer edge (the orange line). The faint box is the 4:3 middle the positions are written for. Click a window to pick it; move and size at 4:3 (double-click goes back). A classic GUI stays 4:3 in the middle, as stock DOOM 3 draws it.

## Problems

At the top of the tree, **Problems** lists what would trouble a player: text too small to read on a TV or a Steam Deck, text hard to make out on what's behind it, a button the gamepad can't get to from where its focus starts, a game value nothing sets, a window off the screen, and a font or picture that isn't there. Hover one to see what to do; click it to pick its window. The level's HUD and the GUIs on its Screens show in the Problems panel too, with **Open the GUI**. A classic file (stock DOOM 3's) gets notes rather than warnings, except for what's missing.

While playing, pressing a button on a Screen goes in the play log, with what it told the game.

## Stopping the game on a GUI event

At Understand, a button's **When pressed** has **Stop the game here**: a breakpoint. At Control, click beside an event's line in the code view (onNamedEvent, onTime and the rest) to put one there; a red dot shows it. While playing, the game stops just after that event runs (a GUI's script runs all at once, so it can't stop halfway). Play pauses, and the GUI panel shows the event, what it does in words, every value it changed (before, then after) and anything it told the game. **Carry on** lets Play go on. The breakpoint stays until you take it off.

## Gamepad

Menus work with a gamepad, a Steam Deck's controls or the arrow keys, with nothing to set up. The D-pad (or the left stick) moves between buttons, **A** (or Enter) presses the one picked, as a click does, and **B** does the menu's Escape. A picked button shows its **focused** look (see States). A slider, choice or list uses the directions it needs itself, such as left and right for a slider.

Each way goes to the nearest button that way. Pick a button to see its arrows on the canvas, or turn on **Gamepad** in the toolbar to see every one. Under **Gamepad** in a button's settings, choose where **Up**, **Down**, **Left** and **Right** go instead; on the top window, choose where it **Starts on** (otherwise the top left button).

Classic files keep stock DOOM 3's behaviour, where only Tab moves between text fields.

## Cutting to a shape

Tick **Cut what's inside to its shape** under **Look**, and a window's text and the windows inside it show only inside it, rounded corners and all. Give a window big round corners and put a picture inside it for a round portrait; or let a long list run inside a panel without spilling over its edges. A window cut inside another is cut to both.

It works on the HUD, in menus and on screens in the world. A classic file can't have it.

At Understand, **And to a picture** cuts to a picture as well: only where the picture is solid (a star, a keyhole, a ring). That works on the HUD and in menus; on a screen in the world only the window's shape cuts.

## Styles

A style is a look that windows share: colours, border, font, text size, corners, a picture. Change the style and every window that uses it changes with it, so all your buttons stay alike.

- **Make one from a window you like:** under **Look**, open **Style** and pick **New style from this window**. The window's look moves into the style, and the window uses it.
- **Use it on another window:** pick the style under that window's **Look**.
- **Change it:** pick the style under **Styles** at the top of the window list, or press **Edit style**. Add a look, change a value, rename it or delete it. A deleted style's windows keep their own settings.
- **One window different:** give it a setting of its own (at Understand, the style's settings show greyed in its list; **Own** copies one so you can change it). A window's own settings win over its style's.
- **Update style** puts a window's own looks into its style, for every window. **Use the style's** takes them away again.

Styles are only in GUIs made in Daedalus: a classic file can't have them.

## Fonts

A GUI made in Daedalus writes in **Inter**, a clear font that stays sharp at any size. Pick another under **Look**, **Font**:

- **Inter** or **Inter SemiBold**, which come with Daedalus.
- **Your own:** drop a .ttf or .otf font file on the editor and it's brought into your project's fonts folder, ready to pick. Make sure its licence lets you ship it with a game.
- **DOOM 3's fonts**, when your DOOM 3 is set up (see [Games](panels/games)). A classic file can only use these.

The game makes each font into a picture of its letters' outlines the first time it's used, and again whenever the font file changes.

## Rounded corners and frames

Under **Look** in a window's settings:

- **Corners** rounds its colour, its picture and its border. The templates' buttons come rounded.
- **Keep edges** (at **Understand**, for a window with a picture) keeps the picture's left, top, right and bottom edges at their size and stretches only the middle. Give it the width of the picture's border, in the picture's pixels: a frame or a panel then looks right however big the window is. `slicescale` in the settings draws those edges bigger or smaller.

## Classic files

**Classic** on the toolbar keeps a file to what stock DOOM 3 reads: a 640 by 480 screen and nothing else new. DOOM 3's own GUIs are classic. A GUI made in Daedalus starts with the line `// daedalus gui 1`, which turns on what's new. You can't make a file classic while it still uses something new: hover over Classic to see what to take away first.

## Coming next

Previews at the Steam Deck's size.
