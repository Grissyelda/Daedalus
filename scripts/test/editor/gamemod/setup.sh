# A stand-in DOOM 3 install: a pak with one level and one material written here. No game data is used.
G="$ASSETS/games/Doom 3"
mkdir -p "$G/base"
: > "$G/Doom3.exe"
python3 - "$G/base/pak000.pk4" "$REPO/content/maps/testmaps/test_room.map" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1], "w") as z:
    z.write(sys.argv[2], "maps/game/stand_in.map")
    z.writestr("materials/stand_in.mtr", "textures/stand_in/wall\n{\n\tdiffusemap\t_white\n}\n")
    # the game's own func_door must win over Daedalus's base one
    z.writestr("def/stand_in.def", 'entityDef func_door\n{\n\t"spawnclass"\t"idDoor"\n\t"stand_in_key"\t"from the game"\n}\n')
PY
# the mod's own files: a level of its own, and an exact copy of the game's material that sharing must leave out
mkdir -p "$WORK/mod_doom3/maps" "$WORK/mod_doom3/materials"
cp "$REPO/content/maps/testmaps/test_room.map" "$WORK/mod_doom3/maps/mine.map"
printf 'textures/stand_in/wall\n{\n\tdiffusemap\t_white\n}\n' > "$WORK/mod_doom3/materials/stand_in.mtr"
