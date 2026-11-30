"""Builds the Windows icons from the PNGs in res/: res/contraforce.ico (the game) and res/builder.ico."""
import os
import sys
from PIL import Image

RES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'res')
SIZES = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]

for name in ('contraforce', 'builder'):
    img = Image.open(os.path.join(RES, name + '.png')).convert('RGBA')
    side = max(img.size)
    sq = Image.new('RGBA', (side, side), (0, 0, 0, 0))
    sq.paste(img, ((side - img.width) // 2, (side - img.height) // 2))
    sq = sq.resize((256, 256), Image.LANCZOS)
    sq.save(os.path.join(RES, name + '.ico'), sizes=SIZES)
    print('wrote', name + '.ico', file=sys.stderr)
