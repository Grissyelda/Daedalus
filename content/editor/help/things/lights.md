@order 1
@alias cards/light light idLight lamp lighting flicker spot
# Lights

The **Light** tab has lights ready to go: **Small**, **Room**, **Big**, **Warm** and **Cool**. Click one to add it in the middle of the view, or drag it where you want it.

In the [Inspector](panels/inspector), the **Light** card has:
- **Colour**: click the swatch to change it.
- **Reach**: how far it lights, in each direction.
- **Shadows**: whether things in its light cast shadows.
- **Kind**: **Point** lights every way; **Spot** lights a cone in one direction, like a lamp or a torch beam. Turn the light (`E`) to aim a spot, and set how far it goes (**Length**) and how wide the beam is at its end (**Width**).
- **Pattern**: what the light looks like. **Plain**, or one of the game's patterns: DOOM 3 has flickering and strobing lights, grates and fans that cast shadows, and fog. Type in the search box to find one.

> Lights changed while the game is paused change in the game straight away. See [Live edits](play/live-edits).

## Fill light

Where none of your lights reach, the level isn't pitch black: a dim **fill light** shows its shape. Click **Level settings** at the top of the Inspector (with nothing selected) and use the **Lighting** card's **Fill light** slider. Keep it low so your lights stand out; 0 is pitch dark, 1 lights everything evenly and hides your lights. The game uses the same setting.

## Looks

The **Lighting** card also has **Look** buttons that set the fill light for a mood: **Bright**, **Normal**, **Moody** and **Pitch dark**. Pick one, then fine-tune with the slider.

## Bake lighting

Real light bounces: a lamp lights the wall, and the wall lights the floor a little. **Bake lighting** (on the same card) works that bounced light out once, plus reflections for shiny surfaces, and saves it with the level. It plays the level for a moment while it works, then stops. In the game, a baked level uses the bounced light instead of the fill light. Bake again after moving lights or walls.
