#!/usr/bin/env python3
"""Draws the icon and the HOME menu banner (needs pillow)."""
import os
from PIL import Image, ImageDraw, ImageFont
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../assets/')
os.makedirs(root, exist_ok=True)
S = 8
def cards(d, x, y, s):
    for dx, dy, fill in ((.22, -.12, '#8FB4F5'), (.11, -.06, '#C5D8FA'), (0, 0, '#FFFFFF')):
        d.rounded_rectangle((x + dx * s, y + (.12 + dy) * s, x + (dx + .72) * s, y + (1 + dy) * s), .09 * s, fill=fill, outline='#1B4AA0', width=int(.025 * s))
    d.line([(x + .17 * s, y + .58 * s), (x + .31 * s, y + .74 * s), (x + .57 * s, y + .4 * s)], fill='#2E8B51', width=int(.1 * s), joint='curve')
icon = Image.new('RGB', (48 * S, 48 * S), '#2866D2'); cards(ImageDraw.Draw(icon), 5 * S, 5 * S, 37 * S)
icon.resize((48, 48), Image.LANCZOS).save(root + 'icon.png')
b = Image.new('RGBA', (256 * S, 128 * S), (0, 0, 0, 0)); d = ImageDraw.Draw(b)
d.rounded_rectangle((4 * S, 20 * S, 252 * S, 108 * S), 14 * S, fill='#2866D2'); cards(d, 20 * S, 36 * S, 56 * S)
d.text((92 * S, 28 * S), 'Kioku', font=ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf', 40 * S), fill='white')
d.text((94 * S, 78 * S), 'flashcards', font=ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf', 17 * S), fill='#D5E3FC')
b.resize((256, 128), Image.LANCZOS).save(root + 'banner.png')
