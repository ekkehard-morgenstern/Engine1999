#!/usr/bin/env python3
# Makes the DATA lines of the indoor pictures of demos/1987.bas (section 70000: wallpapers and paintings) from the owner's generated designs (residue/indoor-designs.zip, unpacked into
# the current directory): crops the tiles of the sheets, scales them to 32 x 32 (wallpaper) / 48 x 48 (paintings), matches every pixel to the palette of demos/lib/w3dkit.lib (15 hues x 16 shades) and
# keeps the 32 most used entries of each picture. Needs ImageMagick (convert). Writes data.txt (the lines without line numbers) and prev.ppm (a preview). Run in the folder of the unpacked PNG files.
import subprocess, math, re, sys
hues=[]
txt=open('/home/ekkehard/Projekte/engine1999/demos/lib/w3dkit.lib').read()
nums=re.findall(r'^\d+ DATA ([\d, ]+)$',txt,re.M)
vals=[]
for l in nums:
    vals+= [int(x) for x in l.replace(' ','').split(',') if x]
hues=[tuple(vals[i*3:i*3+3]) for i in range(15)]
assert len(hues)==15, len(hues)
pal=[]
for h in range(15):
    for s in range(16):
        f=0.06+0.94*s/15
        pal.append((int(hues[h][0]*f),int(hues[h][1]*f),int(hues[h][2]*f)))
def nearest(rgb,cands):
    best=None;bd=1e18
    for i in cands:
        p=pal[i]
        d=(p[0]-rgb[0])**2*0.9+(p[1]-rgb[1])**2*1.2+(p[2]-rgb[2])**2*0.6
        if d<bd: bd=d;best=i
    return best
def load(png,c,r,size):
    x0=4+c*515+14; y0=4+r*516+14
    out=subprocess.check_output(['convert',png,'-crop','472x472+%d+%d'%(x0,y0),'+repage','-filter','Lanczos','-resize','%dx%d!'%(size,size),'-modulate','100,115','-depth','8','ppm:-'])
    # parse P6
    m=re.match(rb'P6\s+(\d+)\s+(\d+)\s+(\d+)\s',out)
    d=out[m.end():]
    return [(d[i],d[i+1],d[i+2]) for i in range(0,len(d),3)]
specs=[
 ('wall','Mid-Century_Wallpaper_Sample_Board',1,0,32),('wall','Mid-Century_Wallpaper_Sample_Board',2,0,32),
 ('wall','Mid-Century_Wallpaper_Sample_Board',0,1,32),('wall','Mid-Century_Wallpaper_Sample_Board',1,1,32),
 ('wall','Mid-Century_Wallpaper_Sample_Board',2,1,32),
 ('wall','Luxurious_Gold-Accented_Wallpaper_Moodboard',1,0,32),('wall','Luxurious_Gold-Accented_Wallpaper_Moodboard',0,1,32),('wall','Luxurious_Gold-Accented_Wallpaper_Moodboard',2,1,32),
 ('art','Six_Impressionist_Scenes_in_Gold_Frames',0,0,48),('art','Six_Impressionist_Scenes_in_Gold_Frames',1,0,48),('art','Six_Impressionist_Scenes_in_Gold_Frames',2,0,48),
 ('art','Six_Impressionist_Scenes_in_Gold_Frames',0,1,48),('art','Six_Impressionist_Scenes_in_Gold_Frames',1,1,48),('art','Six_Impressionist_Scenes_in_Gold_Frames',2,1,48),
 ('art','Gallery_Wall_of_Timeless_Paintings',0,0,48),('art','Gallery_Wall_of_Timeless_Paintings',1,0,48),('art','Gallery_Wall_of_Timeless_Paintings',0,1,48),('art','Gallery_Wall_of_Timeless_Paintings',1,1,48),
]
import os
def src(n):
    for f in os.listdir('.'):
        if f.endswith('.png') and not f.startswith('small_') and f.replace(' ','_').startswith(n): return f
lines=[]
ln=69100
out=[]
for kind,n,c,r,size in specs:
    f=src(n)
    pix=load(f,c,r,size)
    idx=[nearest(p,range(240)) for p in pix]
    # reduce to the 32 most used
    from collections import Counter
    cnt=Counter(idx)
    keep=[i for i,_ in cnt.most_common(32)]
    keep.sort()
    mp={i:keep.index(nearest(pal[i],keep)) for i in cnt}
    out.append((kind,size,keep,[mp[i] for i in idx]))
# emit
res=[]
res.append('DATA %d'%len(out))
for kind,size,keep,px in out:
    hdr=''.join(chr(65+k//16)+chr(65+k%16) for k in keep)
    res.append('DATA "%s",%d,%d,"%s"'%(kind,size,len(keep),hdr))
    for y in range(size):
        res.append('DATA "'+''.join(chr(48+px[y*size+x]) for x in range(size))+'"')
open('data.txt','w').write('\n'.join(res)+'\n')
print(len(res), sum(len(x) for x in res))
# preview: write a composite ppm to check
W=6*100; H=3*100
img=[(255,255,255)]*(W*H)
for k,(kind,size,keep,px) in enumerate(out):
    ox=(k%6)*100; oy=(k//6)*100
    for y in range(size):
        for x in range(size):
            img[(oy+y)*W+ox+x]=pal[keep[px[y*size+x]]]
open('prev.ppm','wb').write(b'P6 %d %d 255\n'%(W,H)+bytes(c for p in img for c in p))
