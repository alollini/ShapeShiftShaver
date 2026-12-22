# compare.py SHOT1.png SHOT3.png: the window's content before and after OvlCheck's drag (60,30)
import sys
from PIL import Image
a = Image.open(sys.argv[1]).convert('RGB'); b = Image.open(sys.argv[2]).convert('RGB')
bad = [(x, y) for y in range(200) for x in range(300)
       if not (88 <= x < 106 and 28 <= y < 46)		# the pointer, in shot 1
       and a.getpixel((60 + x, 120 + y)) != b.getpixel((120 + x, 150 + y))]
print("points that differ:", len(bad), ("in %d,%d - %d,%d" % (min(p[0] for p in bad), min(p[1] for p in bad),
      max(p[0] for p in bad), max(p[1] for p in bad))) if bad else "")
