@order 7
@alias sounds speaker subtitles idSound audio music noise volume
# Sounds

Bring in sounds from anywhere, as **.wav** or **.ogg** files, and put them in the level on a speaker.

## Bring one in

- **Drag the file onto the level.** A speaker that plays it appears where you drop it.
- Drag it onto a panel to bring it in without placing it. It then has its own tile in **Kits**: click or drag that tile to add more speakers playing it.
- On a speaker's **Sound** card, **Bring in a sound...** sets that speaker to play the file you pick.

Bringing in a file with the same name again updates the sound everywhere it plays.

## Words on screen

A sound's **Words on screen** line, on its Sound card, is shown at the bottom of the screen while it plays. Write what's said, or what it sounds like in brackets, such as "[A machine hums]", so players who can't hear it don't miss it. Players can turn them off in **Settings > Sound > Subtitles**.

## Where the sound comes from

A speaker's sound comes from where the speaker stands, getting quieter with distance. For that, a stereo file is played mixed to one channel.

> At **Understand**, **Keep it stereo** plays both sides of a stereo file as it was made. That suits music, but the sound then no longer comes from the speaker's spot.

## What happens to the file

The editor makes a copy the game can play in your project's sound/imported folder, along with a small sound file (sound/imported_*name*.sndshd) holding its settings. Any length up to ten minutes works.

## Smaller files: Ogg

At **Understand**, a sound's card has **Saved as**: **Wave** or **Ogg**.

- **Wave** plays exactly what you brought in. It's the biggest file: a minute of stereo is about 10 MB.
- **Ogg** (Ogg Vorbis) is usually around a tenth of the size and sounds almost the same. Its **Quality** runs from 0 (smallest) to 10 (best). 3 to 6 suits most game sounds; use 8 and up for music.

The wave copy is always kept as the exact original. The Ogg is made from it, so switching back to **Wave**, or trying another quality, never loses anything. The card shows how big the file the game plays is.

> At **Control**, **Save sounds brought in next as Ogg** makes every sound you bring in from then on an Ogg, at the quality of the sound you're looking at.

> Music or a sound for a [cutscene](panels/cutscene): in its panel, **Something else > Play a sound or music**. It can get quieter there, and fade out.
