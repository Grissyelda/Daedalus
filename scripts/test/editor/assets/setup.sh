# an older project (format 0): engine content with a project.daedalus but no format line, a material
# and a level without identities, a level whose rule is in the older quoted form, and a material
# copied with its original's identity
C="$WORK/content"
printf 'name "assettest"\nlook "pbr"\n' > "$C/project.daedalus"
mkmat() {	# mkmat <name> [id]
	idpart=""
	[ -n "${2:-}" ] && idpart="id \"$2\" "
	printf 'textures/%s\n{\n\t// daedalus-material %spreset "Custom" tint "1 1 1" roughness 0.7 metalness 0 glow 0 transparency 0 opacity 1 twosided 0 shadows 1 solid 1 surface "none"\n\tdiffusemap\t_white\n}\n' "$1" "$idpart" > "$C/materials/$1.mtr"
}
mkmat oldmat
mkmat idmat 1111222233334444
mkmat copymat 1111222233334444
sed -e 's#"textures/dev/grid_floor"#"textures/oldmat"#g' \
	-e 's#^"name" "info_player_start_1"#"name" "info_player_start_1"\n"rule1" "when triggered do message "" "Welcome""#' \
	"$C/maps/testmaps/test_room.map" > "$C/maps/testmaps/old_level.map"
grep -q '"rule1"' "$C/maps/testmaps/old_level.map" || { echo "setup: the rule line wasn't added"; exit 1; }
