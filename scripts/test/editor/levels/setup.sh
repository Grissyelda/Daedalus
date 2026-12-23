# the second half runs once the first level is being played
cat > "$WORK/content/levels_playing.cfg" <<'CFG'
// the zone the player starts in sends them on: the editor builds and opens the next level, then the last one ends
editorAwait testmaps/lv_two 40
echo INTWO
editorProblems two
editorAwait stopped 40
echo STOPPED
wait 5
quit
CFG
