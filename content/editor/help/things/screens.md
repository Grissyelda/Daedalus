@order 41
@alias cards/screen screen screens monitor monitors cctv television tv surveillance daedalus_screen
# Screens and monitors

A Screen is a panel on a wall. It shows a GUI you make, or what a camera somewhere else sees, live.

![Two screens and a mirror. Each screen shows what its camera sees](pictures/monitors.jpg)

## Add one

In the **Logic** tab, click **Screen**. It goes in the middle of the view, flat against the wall. Whatever size you make it, what it shows fills its face.

## Show what a camera sees

1. Fly to what the screen should show, and in the **Logic** tab click **Camera**. It sees what you see now.
2. Select the Screen. In its **Screen** card, set **Shows** to the camera.

The picture is live in the editor too. To move the camera, see [Cameras](things/cameras).

> A shortcut: **Shows > A new camera, where I am** makes the camera and picks it in one go.

Several screens can show one camera, and a camera can see a screen.

## Change it while playing

On any [When / Do](things/rules) card, at **Understand**, link to the Screen and pick **Change the camera of**. Then pick another camera, or **Nothing** to make it go dark. Three buttons under a screen make a security desk.

## Show a GUI

**Edit in the GUI panel** opens what the screen shows, or make your own in [the GUI panel](panels/gui). A camera's picture shows through wherever the GUI has no background.

## Keep it quick

Each different camera on a screen you can see draws the level again. Two or three in a room are plenty. Screens that show the same camera cost as much as one.

## It's dark

- The camera has gone: [Problems](panels/problems) says so.
- It's inside a wall, or it's dark where the camera is.
- A rule turned it off.
- Its GUI has a solid background, which covers the picture.
