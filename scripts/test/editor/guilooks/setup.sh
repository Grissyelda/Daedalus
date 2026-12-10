# a 64 by 64 frame picture for the nine-slice: yellow corners and red edges 16 pixels wide, a green middle
python3 - "$WORK/content/guis/assets/test" <<'EOF'
import struct, zlib, os, sys
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
def pixel(x, y):
    edgeX = x < 16 or x >= 48
    edgeY = y < 16 or y >= 48
    if edgeX and edgeY:
        return (240, 220, 40, 255)
    if edgeX or edgeY:
        return (220, 40, 40, 255)
    return (40, 200, 90, 255)
raw = b''.join(b'\x00' + b''.join(bytes(pixel(x, y)) for x in range(64)) for y in range(64))
def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
with open(os.path.join(out, 'frame.png'), 'wb') as f:
    f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 64, 64, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
EOF
