# a 64 by 64 picture with yellow corners, red edges and a green middle, to see where a mask cuts it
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
# a 64 by 64 ring: solid between radius 16 and 30, see-through elsewhere, for a picture mask
python3 - "$WORK/content/guis/assets/test" <<'PYEOF'
import struct, zlib, os, sys, math
out = sys.argv[1]
def pixel(x, y):
    d = math.hypot(x + 0.5 - 32, y + 0.5 - 32)
    return (255, 255, 255, 255 if 16 <= d <= 30 else 0)
raw = b''.join(b'\x00' + b''.join(bytes(pixel(x, y)) for x in range(64)) for y in range(64))
def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
with open(os.path.join(out, 'ring.png'), 'wb') as f:
    f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 64, 64, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
PYEOF
