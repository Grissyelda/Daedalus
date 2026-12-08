@order 7
@alias performance profiler budget fps frame rate steam deck speed
# Performance

**Performance** (in the View menu) says whether your level is light enough for the machine it's for, and where it isn't. It reads the engine's own counters every frame.

## The budget

Pick what the game is for at the top:
- **Steam Deck:** how much the Deck can draw at 60 frames a second. Only counts are used (draws, triangles, lights, things in view). Your PC is much faster than a Deck, so time measured here says little about the Deck, but what is drawn is the same on every machine.
- **This PC, 60 fps** and **This PC, 120 fps:** the counts, and also each frame's time on this PC (16.7 ms or 8.3 ms).

The budgets are rough guides for now. They will be tuned once levels are measured on a real Deck.

Under the picker, a green line says the view is within the budget. A yellow one says what is over it, such as "2400 draws (1500)". The graph shows each frame's time over the last few seconds, with the budget as a line.

## Measuring the game

While you edit, the numbers are the editor's view. To measure the game, **Play** and walk through the level. Every place you pass that's over the budget is kept, with where you stood and which way you looked. Pause (`Esc`) or stop, then open Performance:
- **Heavy places** lists them, the worst first.
- **Look** puts the camera where you stood, facing the same way.
- Problems has a warning, "Over the Steam Deck budget in 2 places", until you play again and stay within it.

## Bringing it down

- **Fewer lights in view.** Each light draws everything it touches again, and again for its shadow. Make lights smaller, or turn off shadows on the small ones.
- **Less in view at once.** Walls, corners and doors between rooms hide what's behind them, and the game doesn't draw what can't be seen. Long open views draw everything in them.
- **Simpler models.** A model with fewer triangles, or fewer copies of it in one view.

## Deeper

> At **Understand**: **Where the time goes** splits each frame into the game's own thinking, finding what's in view, handing it to the GPU and the GPU drawing it. **What's drawn** gives each count with a bar of how much of the budget it uses.

> At **Control**: **Engine counters** adds shadow draws, views drawn, GPU memory and the worst recent frame, and turns on the engine's own stats overlay (`com_showFPS 3`), with each GPU pass timed.
