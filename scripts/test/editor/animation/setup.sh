# test models in $ASSETS, among them Walker.glb, a stick figure with three animations, and
# Awkward.glb, the same figure as other programs write one
python3 "$REPO/scripts/test/assets/make_test_models.py" "$ASSETS"
mkdir -p "$WORK/content/def"
# a definition that takes its animations from the walker's, as DOOM 3's monsters do from each other
cat > "$WORK/content/def/test_heir.def" <<'DEF'
model test_heir {
	inherit animated_walker
}
entityDef test_heir {
	"spawnclass" "idAnimated"
	"model" "test_heir"
	"start_anim" "walk_cycle"
}
DEF
# in play: it walks from the start, waves once and walks on, then nods for good
cat > "$WORK/content/animation_playing.cfg" <<'CFG'
set g_debugTriggers 1
editorScriptAwait 2
wait 6
trigger say_wave
editorScriptAwait 2
wait 6
trigger walker_0
editorScriptAwait 2
wait 6
trigger say_nod
trigger say_nothing
editorScriptAwait 1
wait 6
// paused, an event more on its walk: the game reads the definition again while things are using it
editorPause
wait 5
editorSelect walker_0
editorAnim play walk_cycle
editorAnim add 5 leftfoot
editorSelect heir
editorAnim play walk_cycle
wait 5
editorAnim stop
editorAnim
editorResume
trigger say_walk
editorScriptAwait 1
wait 6
// saved while it waves, and loaded: it finishes the wave and walks on
trigger say_wave
wait 2
savegame animation
wait 3
echo loading the saved game
loadgame animation
editorScriptAwait 2
wait 6
quit
CFG
