mkdir -p "$WORK/content"
# few frames: CI draws without a graphics card, seconds for each. In play: both screens' pictures; then one's off; then it shows the other camera, so both share one picture;
# a saved game has it again; and without their camera they're dark
cat > "$WORK/content/mirrors_playing.cfg" <<'CFG'
wait 8
listCaptures first
trigger go_dark
wait 20
listCaptures one_off
trigger go_a
wait 20
listCaptures same_camera
savegame mirrors
wait 3
loadgame mirrors
wait 8
listCaptures loaded
remove cam_a
wait 20
listCaptures camera_gone
quit
CFG
