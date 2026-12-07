#!/usr/bin/env python3
"""Writes the sounds the editor tests bring in, made from sine tones (no outside files).

    make_test_sounds.py <folder>

  Hum.wav     16-bit stereo, 44.1 kHz, 1 s (left and right at different pitches)
  Click 8.wav 8-bit mono, 22.05 kHz, 0.25 s (a name with a space and a digit)
  tone24.wav  24-bit mono, 48 kHz, 0.5 s
  float.wav   32-bit float stereo, 48 kHz, 0.5 s (WAVE_FORMAT_EXTENSIBLE)
  adpcm.wav   a compressed (MS ADPCM) header, which the editor turns down
  notes.txt   not a sound at all
"""
import math
import os
import struct
import sys


def tone(seconds, rate, freq, volume=0.5):
    n = int(seconds * rate)
    return [volume * math.sin(2 * math.pi * freq * i / rate) for i in range(n)]


def wav(path, fmt_chunk, data):
    body = b'WAVE' + b'fmt ' + struct.pack('<I', len(fmt_chunk)) + fmt_chunk
    body += b'LIST' + struct.pack('<I', 4) + b'INFO'      # a chunk the reader must skip
    body += b'data' + struct.pack('<I', len(data)) + data
    if len(data) % 2:
        body += b'\0'
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', len(body)) + body)


def pcm_fmt(channels, rate, bits, tag=1):
    block = channels * bits // 8
    return struct.pack('<HHIIHH', tag, channels, rate, rate * block, block, bits)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    os.makedirs(out, exist_ok=True)

    left, right = tone(1.0, 44100, 220), tone(1.0, 44100, 330)
    data = b''.join(struct.pack('<hh', int(l * 32767), int(r * 32767)) for l, r in zip(left, right))
    wav(os.path.join(out, 'Hum.wav'), pcm_fmt(2, 44100, 16), data)

    data = bytes(int(128 + s * 127) for s in tone(0.25, 22050, 1000))
    wav(os.path.join(out, 'Click 8.wav'), pcm_fmt(1, 22050, 8), data)

    data = b''
    for s in tone(0.5, 48000, 440):
        v = int(s * 8388607) & 0xFFFFFF
        data += bytes((v & 255, (v >> 8) & 255, (v >> 16) & 255))
    wav(os.path.join(out, 'tone24.wav'), pcm_fmt(1, 48000, 24), data)

    l, r = tone(0.5, 48000, 600), tone(0.5, 48000, 900)
    data = b''.join(struct.pack('<ff', a, b) for a, b in zip(l, r))
    # WAVE_FORMAT_EXTENSIBLE with the IEEE float sub-format
    ext = pcm_fmt(2, 48000, 32, 0xFFFE) + struct.pack('<HHI', 22, 32, 3) + struct.pack('<H', 3) + b'\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71'
    wav(os.path.join(out, 'float.wav'), ext, data)

    wav(os.path.join(out, 'adpcm.wav'), pcm_fmt(1, 22050, 4, 2), bytes(64))

    with open(os.path.join(out, 'notes.txt'), 'w') as f:
        f.write('not a sound\n')


if __name__ == '__main__':
    main()
