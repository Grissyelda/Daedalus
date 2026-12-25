#!/bin/bash
# Takes the pictures in the Help pages again (content/editor/help/pictures), after the editor's look has changed:
#   scripts/content/help_pictures.sh <Daedalus.exe> <ffmpeg>
# It works in a copy of content/, and everything shown is Daedalus' own.
set -e
EXE="$1"; FFMPEG="$2"
HERE="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d)"
cp -r "$HERE/content" "$WORK/content"
cp "$HERE/scripts/content/help_pictures.cfg" "$WORK/content/"
cp "$WORK/content/maps/testmaps/test_room.map" "$WORK/content/maps/testmaps/help_film.map"
cp "$WORK/content/maps/testmaps/test_room.map" "$WORK/content/maps/testmaps/help_monitors.map"
cp "$WORK/content/maps/testmaps/test_room.map" "$WORK/content/maps/testmaps/help_figure.map"
native() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
timeout 100 "$EXE" +set fs_basepath "$(native "$WORK")" +set fs_savepath "$(native "$WORK")/save" +set r_fullscreen 0 \
	+set com_skipIntroVideos 1 +set win_allowMultipleInstances 1 +set win_startX ${X:-0} +set win_startY 0 +set win_background 1 \
	+set r_windowWidth 1700 +set r_windowHeight 1000 +set editor_showWelcome 0 +wait 15 +exec help_pictures.cfg >/dev/null 2>&1 || true
# a picture is the whole window, or the part given: name, crop (w:h:x:y as fractions)
while read -r name crop; do
	[ -n "$name" ] || continue
	IFS=: read -r w h x y <<< "$crop"
	"$FFMPEG" -nostdin -y -loglevel error -i "$(native "$WORK/content/help_$name.tga")" \
		-vf "crop=iw*$w:ih*$h:iw*$x:ih*$y,scale='min(1100,iw)':-2" -q:v 4 "$(native "$HERE/content/editor/help/pictures/$name.jpg")"
	echo "$name"
done <<LIST
editor 1:1:0:0
when_do 1:1:0:0
door 1:1:0:0
cutscene 1:1:0:0
cutscene_things 1:1:0:0
monitors 1:1:0:0
animation 1:1:0:0
LIST
rm -rf "$WORK"
