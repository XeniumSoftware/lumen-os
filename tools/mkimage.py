#!/usr/bin/env python3
import sys
s1,s2,k,out,s2sect=sys.argv[1],sys.argv[2],sys.argv[3],sys.argv[4],int(sys.argv[5])
a=open(s1,"rb").read(); b=open(s2,"rb").read(); c=open(k,"rb").read()
assert len(a)==512 and len(b)==s2sect*512, "stage sizes"
assert len(c)<=0x60000, "kernel too big for low staging buffer (%d)"%len(c)
c+=b"\0"*(-len(c)%512)
img=a+b+c; img+=b"\0"*(-len(img)%(1<<20))
open(out,"wb").write(img); print("image",out,len(img),"bytes; kernel",len(c)//512,"sectors")
