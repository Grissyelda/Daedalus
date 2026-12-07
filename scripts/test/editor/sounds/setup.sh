# test sounds in $ASSETS: wave files of several kinds, and an Ogg Vorbis file made from one with ffmpeg
python3 "$REPO/scripts/test/assets/make_test_sounds.py" "$ASSETS"
if command -v ffmpeg > /dev/null; then
	ffmpeg -loglevel error -y -i "$ASSETS/tone24.wav" -c:a libvorbis -q:a 2 "$ASSETS/Tone.ogg" || ffmpeg -loglevel error -y -i "$ASSETS/tone24.wav" -c:a vorbis -strict -2 -ac 2 "$ASSETS/Tone.ogg"
else
	echo "ffmpeg isn't installed, so the Ogg test file can't be made"
fi
