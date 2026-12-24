# a camera animation of our own in DOOM 3's format, with a cut, and the two classes DOOM 3's definitions have
mkdir -p "$WORK/content/cams" "$WORK/content/def" "$WORK/content/maps/testmaps"
python3 - "$WORK/content/cams/two_shots.md5camera" <<'PY'
import math, sys
rate, frames = 24, []
def frame(x, y, z, yaw, fov):
	# DOOM 3 keeps x y z of the turn, the other way round from the engine's own
	half = math.radians(yaw) / 2
	frames.append("\t( %f %f %f ) ( 0 0 %f ) %f" % (x, y, z, -math.sin(half), fov))
for i in range(49):		# two seconds along x, gently
	f = i / 48.0
	f = f * f * (3 - 2 * f)
	frame(100 + 300 * f, 100, 64, 0, 90)
for i in range(49):		# a cut, then two seconds of turning on the spot, zooming in
	frame(300, 300, 100, 90.0 * i / 48, 90 - 30.0 * i / 48)
with open(sys.argv[1], "w") as out:
	out.write('MD5Version 10\ncommandline ""\n\nnumFrames %d\nframeRate %d\nnumCuts 1\n\ncuts {\n\t48\n}\n\ncamera {\n%s\n}\n' % (len(frames), rate, "\n".join(frames)))
PY
cat > "$WORK/content/def/doomcamera_test.def" <<'DEF'
entityDef func_cameraanim {
	"spawnclass"	"idCameraAnim"
}
entityDef func_cameraview {
	"spawnclass"	"idCameraView"
}
DEF
cat > "$WORK/content/maps/testmaps/cam_test.script" <<'SCRIPT'
void cam_wait() {
	sys.trigger( $cam_a );
	sys.waitFor( $cam_a );
	sys.println( "waited for cam_a" );
}
SCRIPT
cp "$WORK/content/maps/testmaps/cam_test.script" "$WORK/content/maps/testmaps/cam_made.script"
cat > "$WORK/content/cam_playing.cfg" <<'CFG'
script cam_wait();
wait 60
getviewpos
wait 300
echo AFTER
quit
CFG
