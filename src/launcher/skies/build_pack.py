"""Build the palette pack: 6 base skies + recoloured variants, and map every atlas area to a sky.

Run: python build_pack.py   (PIL only.)
Outputs: art/ PNGs, palette-assignments.csv, area-skybox.csv, palette-pack-guide.jpg,
palette-assignments.json. DDS encoding runs separately with the project tool.
"""
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
import csv,json,statistics as st
D=Path(__file__).resolve().parent
ROOT=D.parents[1]
BASE={'Red Vale':D/'art'/'red-vale.png','Dreadnought':D/'art'/'dreadnought.png','Alpine':D/'art'/'alpine.png','Coast':D/'art'/'coast.png','Night':D/'art'/'night.png','Cemetery Vigil':D/'art'/'cemetery-vigil.png'}
ATLAS=D.parents[0]/'Colour Atlas'/'Public evidence'
KEY=json.loads((ATLAS/'palette-key-dump.json').read_text('utf8'))
AREA=list(csv.DictReader((ATLAS/'Public area palettes.csv').open(encoding='utf-8-sig')))
DIRECT_T=16.0
# Hand-picked variant sources where the nearest-base rule would tint from the wrong family.
SRC={'Lagoon / teal':'Coast','Ash / silver':'Red Vale','Crimson / umber':'Dreadnought',
     'Moss / olive':'Dreadnought','Warm earth / sepia':'Dreadnought'}
# Direct-stem pins: keep the authored pack identity when new art shifts a base ramp.
PIN={'Midnight blue':'Night','Violet / plum':'Night'}
def hexlab(h):
 h=h.strip('#');r,g,b=[int(h[i:i+2],16)/255 for i in (0,2,4)]
 f=lambda v:((v+.055)/1.055)**2.4 if v>.04045 else v/12.92
 r,g,b=f(r),f(g),f(b);X=.4124*r+.3576*g+.1805*b;Y=.2126*r+.7152*g+.0722*b;Z=.0193*r+.1192*g+.9505*b
 x,y,z=X/.95047,Y,Z/1.08883;g2=lambda t:t**(1/3) if t>.008856 else 7.787*t+16/116
 return (116*g2(y)-16,500*(g2(x)-g2(y)),200*(g2(y)-g2(z)))
def labdist(a,b):return sum((p-q)**2 for p,q in zip(a,b))**.5
def rgb2lab(t):return hexlab('#%02X%02X%02X'%tuple(int(v) for v in t))
def sky_pixels(p):
 im=Image.open(p).convert('RGB');w,h=im.size
 return [im.getpixel((x,y)) for y in range(0,int(h*.62),5) for x in range(0,w,9)]
def base_ramp(px):
 lum=lambda v:.2126*v[0]+.7152*v[1]+.0722*v[2];px=sorted(px,key=lum);n=len(px)
 mean=lambda part:tuple(round(st.mean(v[j] for v in part)) for j in range(3))
 return {'s':mean(px[:n//10]),'m':mean(px[n//3:2*n//3]),'l':mean(px[-n//20:])}
def ramp_rgb(cat):
 e=next(r for r in KEY if r['Category']==cat)
 return {k:tuple(int(e[c].strip('#')[i:i+2],16) for i in (0,2,4)) for k,c in (('s','Shadow'),('m','Midtone'),('l','Light'))}
def remap(im,br,tr):
 """Per-channel piecewise-linear curve pinning the base image's shadow/mid/light to the target ramp."""
 chans=im.split();outs=[]
 for c in range(3):
  xs=[0,br['s'][c],br['m'][c],br['l'][c],255];ys=[0,tr['s'][c],tr['m'][c],tr['l'][c],255]
  xs=[max(0,min(255,v)) for v in xs];lut=[0]*256
  for v in range(256):
   for i in range(4):
    if v<=xs[i+1]:
     t=(v-xs[i])/max(1e-6,xs[i+1]-xs[i]);lut[v]=int(round(max(0,min(255,ys[i]+t*(ys[i+1]-ys[i])))));break
   else:lut[v]=ys[4]
  outs.append(chans[c].point(lut))
 return Image.merge('RGB',outs)
def main():
 (D/'art').mkdir(exist_ok=True)
 bmid={k:base_ramp(sky_pixels(p))['m'] for k,p in BASE.items()}
 bramp={k:base_ramp(sky_pixels(p)) for k,p in BASE.items()}
 print('base midtones',bmid)
 cats=[r['Category'] for r in KEY if r['Category']!='Reference only'];assign={}
 for cat in cats:
  cl=rgb2lab(ramp_rgb(cat)['m']);ds={k:labdist(rgb2lab(v),cl) for k,v in bmid.items()}
  best=min(ds,key=ds.get);assign[cat]={'base':best,'dist':round(ds[best],1),'direct':ds[best]<=DIRECT_T}
  print(f"{cat:20s} best={best:14s} d={ds[best]:5.1f} {'DIRECT' if assign[cat]['direct'] else 'variant'}")
 for name,p in BASE.items():
  dst=D/'art'/(name.lower().replace(' ','-')+'.png')
  if not dst.exists():dst.write_bytes(p.read_bytes())
 for cat in cats:
  a=assign[cat]
  if cat in PIN:a['sky']=PIN[cat].lower().replace(' ','-');a['base']=PIN[cat];a['direct']=True;continue
  if a['direct'] and cat not in SRC:a['sky']=a['base'].lower().replace(' ','-');continue
  base=SRC.get(cat,a['base']);a['base']=base;a['direct']=False
  src=Image.open(D/'art'/(base.lower().replace(' ','-')+'.png')).convert('RGB')
  slug='variant-'+cat.lower().replace(' / ','-').replace(' ','-')
  remap(src,bramp[a['base']],ramp_rgb(cat)).save(D/'art'/(slug+'.png'))
  a['sky']=slug
 rows=[]
 for r in AREA:
  cat=r['palette'];a=assign.get(cat)
  rows.append(dict(area=r['name'],ids=r['ids'],section=r['section'],category=cat,evidence=r['status'],skybox=a['sky'] if a else '(reference)'))
 with (D/'area-skybox.csv').open('w',encoding='utf-8-sig',newline='') as f:
  wr=csv.DictWriter(f,fieldnames=list(rows[0]));wr.writeheader();wr.writerows(rows)
 with (D/'palette-assignments.csv').open('w',encoding='utf-8-sig',newline='') as f:
  wr=csv.DictWriter(f,fieldnames=['category','skybox','kind','source_base','lab_distance','areas','measured','guessed']);wr.writeheader()
  for cat in cats+['Reference only']:
   a=assign.get(cat);n=sum(1 for r in rows if r['category']==cat)
   key=next((r for r in KEY if r['Category']==cat),{})
   wr.writerow(dict(category=cat,skybox=a['sky'] if a else '(reference)',kind=('base' if a and a['direct'] else 'variant' if a else '—'),source_base=a['base'] if a else '',lab_distance=a['dist'] if a else '',areas=n,measured=key.get('Measured areas') or 0,guessed=key.get('Name-guessed areas') or 0))
 CW,CH=470,250;cols=3;rowsn=(len(cats)+cols-1)//cols
 W=cols*(CW+16)+16;H=rowsn*(CH+52)+80
 im=Image.new('RGB',(W,H),'#151b21');dr=ImageDraw.Draw(im)
 fb=ImageFont.truetype('segoeuib.ttf',30);fs=ImageFont.truetype('segoeui.ttf',17)
 dr.text((20,16),'Palette pack — 6 base skies + recoloured variants',font=fb,fill='#f2eee4')
 for i,cat in enumerate(cats):
  x=16+(i%cols)*(CW+16);y=72+(i//cols)*(CH+52);a=assign[cat]
  dr.text((x,y),f'{cat}  →  {a["sky"]}',font=fs,fill='#c8d6d2')
  fn=D/'art'/(a['sky']+'.png')
  if fn.exists():
   im.paste(Image.open(fn).convert('RGB').resize((CW,CH)),(x,y+22))
   dr.text((x,y+CH+26),('base sky' if a['direct'] else 'variant of '+a['base']),font=fs,fill='#8fa39f')
 im.save(D/'palette-pack-guide.jpg',quality=90)
 (D/'palette-assignments.json').write_text(json.dumps(assign,indent=1))
 print('rows',len(rows),'| pack written to',D)
if __name__=='__main__':main()
