#!/usr/bin/env python3
import argparse
from PIL import Image, ImageOps

p=argparse.ArgumentParser(description="Convert an image to an exact-size binary PPM for the ST7735S demo")
p.add_argument("input")
p.add_argument("output")
p.add_argument("--width",type=int,default=80)
p.add_argument("--height",type=int,default=160)
p.add_argument("--rotate",type=int,default=0,choices=(0,90,180,270))
a=p.parse_args()
img=Image.open(a.input).convert("RGB")
if a.rotate: img=img.rotate(a.rotate,expand=True)
# Image.Resampling was added in Pillow 9.1.0.  JetPack may provide an older
# Pillow release, where the filters are constants directly under Image.
resampling = getattr(Image, "Resampling", Image)
img=ImageOps.fit(img,(a.width,a.height),method=resampling.LANCZOS)
img.save(a.output,format="PPM")
