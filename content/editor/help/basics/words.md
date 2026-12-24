@order 9
@alias glossary words word meaning dictionary terms jargon definition entity
# Words

What the words mean, in plain terms. Daedalus uses few special ones; the others are here because you'll meet them in DOOM 3's own files, or when other people talk about making levels.

## Building

- **Brush**: a solid block, the stuff levels are made of. Walls, floors and stairs are brushes. See [Shapes](tools/shapes).
- **Face**: one side of a brush. Each can have a material of its own.
- **Curve** (or **patch**): a smooth sheet that bends, for pipes and arches. See [Curves](cards/curve).
- **Material**: what a surface looks like, and what it sounds like to walk on. See [the Material panel](panels/material).
- **Texture**: a picture used in a material.
- **Grid**: the steps things move in when you drag them, so walls meet exactly.
- **Unit**: how sizes are counted. One is about an inch (2.5 cm); the player is about 74 tall, and a doorway is comfortable at 96 wide and 112 high.
- **Piece** (elsewhere **prefab**): something you made once and use many times. See [Pieces](pieces/pieces).

## Things

- **Thing** (in DOOM 3's files, **entity**): anything placed in a level that isn't plain wall: a light, a door, a monster, a sound.
- **Setting** (or **key**, **spawnarg**): one fact about a thing, such as its colour. The Inspector shows them on cards.
- **Player start**: where the player appears.
- **Trigger zone**: an invisible box that notices the player. See [Trigger zones](things/trigger-zones).
- **When / Do**: a rule. *When* something is noticed, *do* these. See [When / Do](things/rules).
- **Set off** (or **trigger**, **activate**): to make a thing do what it does: a lift goes, a light switches.
- **Link** (or **target**): how one thing knows which other it sets off.

## Playing

- **Build** (or **compile**, **dmap**): turning the level you edit into what the game loads. See [Building](play/building).
- **Leak**: a gap to the empty void outside the level. The build shows it as a red line.
- **HUD**: what's drawn over the game, such as health and ammo.
- **GUI**: anything with buttons or words on a screen: the HUD, menus, a computer in the level. See [the GUI panel](panels/gui).
- **PDA**: the handheld the player keeps messages and objectives on. See [PDAs](things/pdas).
- **Cutscene**: a scene the player watches. See [Cutscenes](panels/cutscene).
- **Checkpoint**: a place the player starts again from.

## Under the hood

- **Project** (or **mod**): your game's folder. See [Levels and projects](basics/levels-and-projects).
- **Portal**: a door-shaped sheet that tells the game what can't be seen from where, so it draws less. See [Portals](things/portals).
- **Script**: instructions written as text, for what cards and graphs can't do. See [the Script panel](panels/script).
- **Def**: a file saying what kinds of thing there are and their usual settings.
- **id Tech 4**: the engine, the program that runs DOOM 3 and your game.
