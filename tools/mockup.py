#!/usr/bin/env python3
"""Draws docs/img/3ds.svg, the console around the screenshots. 1 unit is 1 pixel of its screens, at the real proportions."""
import os
W, H = 700, 796
o = []
a = o.append
def rect(x, y, w, h, r, fill, more=''): a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" {more}/>')
def circle(x, y, r, fill, more=''): a(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{fill}" {more}/>')
def letter(x, y, text, size, fill='#c9d2de'): a(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="middle" font-family="Arial,Helvetica,sans-serif" font-weight="700">{text}</text>')
a(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}">')
a('<defs><linearGradient id="s" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3f7fe6"/><stop offset="1" stop-color="#1d4fae"/></linearGradient>'
  '<linearGradient id="f" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2b323d"/><stop offset="1" stop-color="#1b2028"/></linearGradient>'
  '<radialGradient id="p" cx=".5" cy=".45" r=".6"><stop offset="0" stop-color="#6d7888"/><stop offset=".75" stop-color="#97a2b1"/><stop offset="1" stop-color="#5a6473"/></radialGradient>'
  '<linearGradient id="k" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4a5361"/><stop offset="1" stop-color="#2c333e"/></linearGradient></defs>')
# lid
rect(2, 2, W - 4, 386, 34, 'url(#s)'); rect(12, 11, W - 24, 368, 27, 'url(#f)')
rect(132, 48, 436, 274, 12, '#07090c'); rect(149, 65, 402, 242, 2, '#000')
circle(350, 32, 5, '#07090c'); circle(350, 32, 2, '#3a4657')
for side in (72, 628):
    for i in range(3):
        for j in range(4): circle(side - 15 + i * 15, 165 + j * 15, 3.2, '#07090c')
# hinge
rect(20, 380, 660, 34, 8, '#163d88'); rect(118, 378, 464, 38, 9, '#1b222c'); rect(118, 382, 464, 4, 2, '#3a4453')
rect(20, 380, 88, 34, 9, 'url(#s)'); rect(592, 380, 88, 34, 9, 'url(#s)')
# body
rect(2, 406, W - 4, 388, 34, 'url(#s)'); rect(12, 415, W - 24, 370, 27, 'url(#f)')
rect(175, 432, 350, 268, 10, '#07090c'); rect(189, 445, 322, 242, 2, '#000')
circle(96, 512, 47, '#12161c'); circle(96, 512, 39, 'url(#p)'); circle(96, 512, 27, '#7e8998')
a('<path d="M84 598h24a4 4 0 0 1 4 4v20h20a4 4 0 0 1 4 4v24a4 4 0 0 1-4 4h-20v20a4 4 0 0 1-4 4H84a4 4 0 0 1-4-4v-20H60a4 4 0 0 1-4-4v-24a4 4 0 0 1 4-4h20v-20a4 4 0 0 1 4-4z" fill="url(#k)" stroke="#12161c" stroke-width="3"/>')
circle(96, 638, 8, '#262c36')
for x, y, t in ((604, 484, 'X'), (604, 562, 'B'), (565, 523, 'Y'), (643, 523, 'A')):
    circle(x, y, 21, '#12161c'); circle(x, y, 18.5, 'url(#k)'); letter(x, y + 7, t, 19)
rect(189, 712, 322, 36, 8, '#12161c')
for i, t in enumerate(('SELECT', 'HOME', 'START')): rect(192 + i * 106, 715, 104, 30, 6, 'url(#k)'); letter(244 + i * 106, 735, t, 13)
circle(628, 735, 17, '#12161c'); circle(628, 735, 14, 'url(#k)')
a('<path d="M628 727v8M622.500 730a7.500 7.500 0 1 0 11 0" fill="none" stroke="#c9d2de" stroke-width="2" stroke-linecap="round"/>')
a('</svg>')
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../docs/img/3ds.svg'), 'w').write('\n'.join(o))
