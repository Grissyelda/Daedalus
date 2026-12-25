@order 9
# Model card

For things showing a model file.

- **Size** shows how big the model is, in meters. Hover it for game units.
- **Made in** sets the size: what the model was made in. glTF files are made in meters.
- **Turn** turns the model itself a quarter left or right, for every copy.
- **Falls like a ragdoll** shows for a model with a skeleton. When you play, it goes limp and falls, and things knock it about. Daedalus makes the ragdoll from the skeleton: a body along each longer bone, joined so they bend like limbs. It's made again when the model updates. Characters brought in as .fbx come in without their skeleton; export them as glTF (.glb) to make them ragdolls or play their animations.
- **From** is the file it came from. Save that file again and the model updates by itself; **Update now** reads it straight away, and **Show the file** opens its folder.
- Notes in yellow are things the import couldn't do, such as a see-through material drawn with cut-out edges. They're in Problems too.

> At **Understand** and above, a ragdoll's **Waits until hit** keeps it standing as placed until something hits it. At **Control**, the card says how many bodies and joints the ragdoll has; its files are af/imported_<name>.af and def/imported_<name>.def.

Size, turn and ragdoll change every copy of the model, in every level. `Ctrl+Z` takes them back.

See [Models](things/models).
