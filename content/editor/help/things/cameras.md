@order 43
@alias cards/camera camera cameras security view fov lens daedalus_camera func_cameraview idCameraView
# Cameras

A camera stays where you put it. A [Screen](things/screens) can show what it sees, or the player can look through it for a while: at the door they just opened, for example.

For a camera that moves, make a [Cutscene](panels/cutscene).

## Add one

Fly to what it should see. In the **Logic** tab, click **Camera**. It's put where you are, facing your way.

## The Camera card

- **Look through it** takes you to where it is.
- **Put it where I am** moves it to you: fly to what it should see, then press this.
- **Lens**: low zooms in, high shows it all.
- **Shows when it's set off**: a button, a [trigger zone](things/trigger-zones) or a rule makes the player look through it, and setting it off again gives them their own view back. A Screen doesn't need this.

> At **Understand**, **Looks at** keeps a thing in the middle of its picture, and **Moves with** puts the camera on a thing that moves. A screen follows both.
