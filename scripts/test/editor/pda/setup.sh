# a sound for the audio log, and the part that runs while the level's played
mkdir -p "$WORK/content/sound"
python3 - "$WORK/content/sound/pda_log.wav" <<'PY'
import math, struct, sys, wave
w = wave.open(sys.argv[1], "wb")
w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
w.writeframes(b"".join(struct.pack("<h", int(6000 * math.sin(i * 0.06))) for i in range(44100 * 3)))
w.close()
PY
cat > "$WORK/content/sound/pda_log.sndshd" <<'SND'
pda_log
{
	minDistance	1
	maxDistance	10
	global
	sound/pda_log.wav
}
SND
cat > "$WORK/content/pda_playing.cfg" <<'CFG'
// the zone the player starts in sends a message and gives an objective, before any PDA is found
wait 90
echo GIVEN
pda
wait 5
pda show pda_none pda_personal listPDA_item_0 listPDAEmail_item_0 PDAEmailTitle PDAEmailText objective1 objectivetitle1 objectivetext1 objective2
screenshot pda_own.tga
wait 2
echo LOOKED
// its own key puts it away
pda key TAB
wait 5
// the guard's PDA, picked up, then their messages, and their log played and stopped
setviewpos 300 300 68
wait 60
pda
wait 5
pda pick listPDA 1
pda show pda_name pda_title pda_location PDASecurityClearance pda_personal listPDA_item_1 listPDAEmail_item_0 listPDAEmail_item_1 listPDAEmail_item_2 audioLogCount PDAAudioInfo
screenshot pda_guard.tga
wait 2
pda pick listPDAEmail 1
pda show PDAEmailTitle PDAEmailText
// a press on Audio logs, then on Play, as the mouse does it
pda click 360 90
pda click 270 392
wait 5
pda show pda_playing
screenshot pda_log.tga
wait 2
echo STOPPING
pda do stoppdaaudio
wait 5
pda show pda_playing
// its own button
pda do close
wait 5
editorStop
wait 5
quit
CFG
