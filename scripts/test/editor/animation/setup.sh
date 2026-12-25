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
// saved again with other bones while the game runs: that waits until it stops
conDump changing_back
editorScriptAwait 2
editorReimport changing
wait 5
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
editorStop
editorScriptAwait 1
wait 6
editorSelect changing_0
editorAnim
// an animation that isn't there stops the game as it starts: it says so
editorAnim start nosuch
editorSave testmaps/animation_test
map testmaps/animation_test
editorScriptAwait 1
wait 10
quit
CFG
# changing.glb: one figure, then the other (its bones in another order) once the editor writes
# changing_now.txt, and the first again at changing_back.txt; as someone saving it in Blender would
cp "$ASSETS/Walker.glb" "$ASSETS/changing.glb"
(
	for which in "changing_now Awkward" "changing_back Walker"; do
		set -- $which
		for i in $(seq 1 4000); do
			find "$WORK" -name "$1.txt" 2> /dev/null | grep -q . && break
			[ -d "$WORK" ] || exit 0
			sleep 0.2
		done
		cp "$ASSETS/$2.glb" "$ASSETS/changing.new" && mv "$ASSETS/changing.new" "$ASSETS/changing.glb"
	done
) > /dev/null 2>&1 &
