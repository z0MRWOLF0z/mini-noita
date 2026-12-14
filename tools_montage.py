import sys
from PIL import Image
# usage: montage.py out.png in1.ppm in2.ppm ...
out=sys.argv[1]; ims=[Image.open(p) for p in sys.argv[2:]]
w=sum(i.width for i in ims)+4*(len(ims)-1); h=max(i.height for i in ims)
m=Image.new("RGB",(w,h),(255,255,255)); x=0
for i in ims: m.paste(i,(x,0)); x+=i.width+4
m=m.resize((m.width//2,m.height//2),Image.NEAREST); m.save(out)
