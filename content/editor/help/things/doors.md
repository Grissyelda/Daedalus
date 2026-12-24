@order 2
@alias cards/door func_door idDoor door doors gate
# Doors

A door is a brush that slides. Draw or place the brush the size of the door, select it, and in the **Logic** tab pick the door under **Turn into**.

![A door, and its card. The violet box is where it goes when it opens.](pictures/door.jpg)

In the [Inspector](panels/inspector), the **Door** card sets:
- **Direction**: where it slides to. The violet arrow in the view shows it.
- **Wait**: how long it stays open.
- **Start open** and **Locked**.

It opens when the player comes near, unless it's locked. **Undo it** in the Logic tab turns it back into plain brushes.
