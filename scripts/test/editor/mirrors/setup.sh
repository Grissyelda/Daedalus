mkdir -p "$WORK/content"
# few frames: CI draws without a graphics card, seconds for each; a PC
# draws so many that a second is needed too. In play: both screens' pictures; then one's off; then it shows the other camera, so both share one picture;
# a saved game has it again; and without their camera they're dark
cat > "$WORK/content/mirrors_playing.cfg" <<'CFG'
wait 8
listCaptures first
trigger go_dark
editorScriptAwait 1
wait 6
listCaptures one_off
trigger go_a
editorScriptAwait 1
wait 6
listCaptures same_camera
savegame mirrors
wait 3
loadgame mirrors
editorScriptAwait 1
wait 6
listCaptures loaded
remove cam_a
editorScriptAwait 1
wait 6
listCaptures camera_gone
quit
CFG
