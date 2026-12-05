#!/usr/bin/env python3
# Generates kernel/font_data.c: anti-aliased Inter glyph atlases (ASCII 32..126).
from PIL import ImageFont, Image, ImageDraw
D="/usr/share/fonts/opentype/inter/"
FONTS=[("regular","Inter-Regular.otf",13),("bold","Inter-SemiBold.otf",13),("small","Inter-Medium.otf",11),("title","Inter-SemiBold.otf",24)]
out=['#include "font.h"','']
tabs=[]
for name,f,size in FONTS:
    font=ImageFont.truetype(D+f,size)
    asc,desc=font.getmetrics(); h=asc+desc
    data=[];glyphs=[];off=0
    for c in range(32,127):
        ch=chr(c); adv=round(font.getlength(ch))
        bb=font.getbbox(ch) if c!=32 else (0,0,0,0)
        w=max(bb[2],adv)+1 if c!=32 else adv
        im=Image.new("L",(w,h),0); ImageDraw.Draw(im).text((0,0),ch,font=font,fill=255)
        px=list(im.getdata()); data+=px
        glyphs.append((off,w,adv)); off+=w*h
    out.append(f"static const unsigned char {name}_px[]={{"+",".join(map(str,data))+"};")
    out.append(f"static const struct glyph {name}_gl[95]={{"+",".join("{%d,%d,%d}"%g for g in glyphs)+"};")
    tabs.append((name,h,asc))
out.append("const struct font fonts[FONT_COUNT]={")
for n,h,a in tabs: out.append(f' {{{n}_px,{n}_gl,{h},{a}}},')
out.append("};")
open("kernel/font_data.c","w").write("\n".join(out)+"\n")
print({n:(h,a) for n,h,a in tabs})
