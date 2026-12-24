mkdir -p "$WORK/content"
# in play: both screens' pictures; then one's off; then it shows the other camera, so both share one picture;
# a saved game has it again; and without their camera they're dark
cat > "$WORK/content/mirrors_playing.cfg" <<'CFG'
wait 8
listCaptures first
wait 240
listCaptures one_off
wait 300
listCaptures same_camera
savegame mirrors
wait 60
loadgame mirrors
wait 120
listCaptures loaded
remove cam_a
wait 20
listCaptures camera_gone
quit
CFG
