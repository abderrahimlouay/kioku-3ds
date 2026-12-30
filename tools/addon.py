#!/usr/bin/env python3
"""Packs anki-addon as build-3ds/kioku.ankiaddon."""
import os, zipfile
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.makedirs(root + '/build-3ds', exist_ok=True)
with zipfile.ZipFile(root + '/build-3ds/kioku.ankiaddon', 'w', zipfile.ZIP_DEFLATED) as z:
    for name in ('__init__.py', 'merge.py', 'manifest.json'): z.write(root + '/anki-addon/' + name, name)
print('build-3ds/kioku.ankiaddon')
