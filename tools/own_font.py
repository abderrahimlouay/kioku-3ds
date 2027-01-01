#!/usr/bin/env python3
"""Packs two font files of your own for the interface: own_font.py REGULAR BOLD FOLDER. Their licence may forbid passing them on:
they are never part of this repository, and the packed copies are not plain font files. See "A font of your own" in the README."""
import sys
def packed(data):
    state, out = 0x6B696F6B, bytearray(len(data))
    for i, b in enumerate(data):
        state ^= state << 13 & 0xFFFFFFFF; state ^= state >> 17; state ^= state << 5 & 0xFFFFFFFF
        out[i] = b ^ (state >> 11 & 255)
    return out
for source, name in zip(sys.argv[1:3], ('own.bin', 'own-bold.bin')):
    data = open(source, 'rb').read()
    assert data[:4] in (b'OTTO', b'\0\1\0\0'), source + ' is not an OpenType font'
    open(sys.argv[3] + '/' + name, 'wb').write(packed(data))
