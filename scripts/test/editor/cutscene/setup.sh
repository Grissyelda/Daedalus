# what runs while the level's played: the cutscene goes, is looked at in the middle, and ends
cat > "$WORK/content/cut_playing.cfg" <<'CFG'
echo STARTED
wait 60
getviewpos
screenshot cut_middle.tga
wait 3
// the mover has moved although a cutscene is on
wait 200
echo AFTER
getviewpos
// a second time does nothing, as it's for the first time only
trigger cut_a
wait 5
echo AGAIN
quit
CFG
