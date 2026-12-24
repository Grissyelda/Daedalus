python3 "$REPO/scripts/test/assets/make_test_sounds.py" "$ASSETS"
# where the camera and the lift are, half way up and at the top
mkdir -p "$WORK/content/maps/testmaps"
cat > "$WORK/content/maps/testmaps/ride_test.script" <<'SCRIPT'
void ride_wait() {
	sys.trigger( $cut_b );
	sys.waitFor( $cut_b );
	sys.println( "waited for it, lift at " + $lift_a.getWorldOrigin() );
}
SCRIPT
cat > "$WORK/content/ride_playing.cfg" <<'CFG'
echo STARTED
// after its last view, the camera is still on the lift, up and turned
wait 150
getviewpos
skipCutscene
wait 10
echo AFTER
script ride_wait();
wait 150
echo AGAIN
quit
CFG
