# the level's own script says where things are; the console's own quotes don't reach it
mkdir -p "$WORK/content/maps/testmaps"
cat > "$WORK/content/maps/testmaps/things_test.script" <<'SCRIPT'
void things_say() {
	sys.println( "lift at " + $lift_a.getWorldOrigin() );
	sys.println( "box turned " + $box_a.getAngles() );
	sys.println( "lamp coloured " + $lamp_a.getColor() );
}
SCRIPT
# what runs while the level's played: in the middle of the cutscene, and after it
cat > "$WORK/content/things_playing.cfg" <<'CFG'
echo STARTED
wait 60
script things_say();
screenshot things_middle.tga
wait 200
echo AFTER
script things_say();
echo AGAIN
quit
CFG
