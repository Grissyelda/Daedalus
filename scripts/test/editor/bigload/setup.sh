# a level with 600 lights and things: big enough to go into the view a part each frame
python3 - "$REPO/content/maps/testmaps/test_room.map" "$WORK/content/maps/testmaps/big.map" <<'PY'
import sys
text = open( sys.argv[1] ).read()
for i in range( 600 ):
    name = 'light' if i % 3 == 0 else 'info_null'
    text += '{\n"classname" "%s"\n"name" "big_%d"\n"origin" "%d %d 64"\n"light_radius" "48 48 48"\n}\n' % ( name, i, 64 + i % 25 * 24, 64 + i // 25 * 24 )
open( sys.argv[2], 'w' ).write( text )
PY
