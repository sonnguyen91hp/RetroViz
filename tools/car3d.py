# Gives the rear-view outlines in cars.py depth, so the app can turn the car and show its side.
# Units: half a car width = 1, x right, y up from the ground, z forward from the tail.
# Only the right flank is built; the app mirrors the whole car for a left turn.
import math
import cars
CAM=7.0; HOR=1.22; ZP=1.0; LEN=4.7
DIM={'camaro':dict(deck=.61,roofY=.93,w=1.0,roofW=.40,cab=.63,fast=0),'challenger':dict(deck=.595,roofY=.90,w=1.04,roofW=.44,cab=.66,fast=0),
     'mustang':dict(deck=.635,roofY=.92,w=.98,roofW=.38,cab=.58,fast=.06)}
def bz(start,*s,n=10): return cars.path(start,*s,n=n)
def lift(x,y,z):   # the 3D point at depth z that lands on (x,y) in the straight rear view
    s=1+z/CAM; return (x*s,HOR-(HOR-y)*s,z)
def car(name):
    D=DIM[name]; w=D['w']; d=D['deck']; d2=d+.09; ry=D['roofY']+.09
    sg=1; out=[]   # sg: which flank
    add=lambda role,cl,pts,fill=False: out.append((role,cl,pts,fill))
    def solid(pts): add('silhouette',True,pts); add('body',True,pts)
    taper=lambda z:1-.10*(max(0,z)/LEN)**3
    def fx(y,z):                                 # half width of the body side at a height
        b=.99 if y<.40 else .99-.06*((y-.40)/(d-.40))**2
        if y<.32: b-=.10*((.32-y)/.2)**2
        return b*.985*w*taper(z)
    # belt line along the car: hip over the rear wheel, slight dip at the door, flat front fender
    belt=bz((0,d+.005),('C',(.4,d+.035),(1.1,d+.045),(1.8,d+.005)),('C',(2.4,d-.02),(3.2,d-.005),(4.2,d-.02)),
            ('C',(4.5,d-.025),(LEN,d-.05),(LEN,d-.12)),n=12)
    # upper surface: trunk, fender tops and bonnet as one plane between the two belt lines
    side=lambda s,prof:[(s*fx(y,z),y,z) for z,y in prof]
    prof=[p for p in belt if p[1]>=d-.05]
    # wheels, then the flank with arches cut out so the tyres sit inside it
    ell=lambda zc,r,n=28:[(zc+r*math.cos(2*math.pi*i/n),.235+r*.95*math.sin(2*math.pi*i/n)) for i in range(n)]
    S=lambda pr,ins=0.:[(sg*(fx(y,z)-ins),y,z) for z,y in pr]
    for zc in (3.85,1.0):
        t=S(ell(zc,.265),.04); add('silhouette',True,t); add('detail',True,t)
        add('detail',True,S(ell(zc,.165),.04)); add('detail',True,S(ell(zc,.04,10),.04))
    arch=lambda zc,r=.325:[(zc+r*math.cos(math.pi*i/16),.19+r*math.sin(math.pi*i/16)) for i in range(17)]
    solid(S(belt+[(LEN,.24),(LEN-.1,.17)]+arch(3.85)+[(3.35,.13),(1.5,.13)]+arch(1.0)+[(.5,.15),(.12,.12),(0,.20)]))
    add('detail',False,S([(z,d-.13-.01*z/4) for z in (.1,1,2,3,4,4.6)]))            # shoulder crease
    for z in (1.95,3.15): add('detail',False,S([(z,d-.01),(z+.02,.35),(z-.02,.14)]))   # door shut lines
    add('detail',True,S([(2.12,d-.17),(2.32,d-.17),(2.32,d-.195),(2.12,d-.195)]))      # handle
    solid(side(1,prof)+side(-1,prof)[::-1])
    # cabin: rear pillar foot, roof and windscreen from the rear-view drawing, given depth
    zt=2.0; cb=D['cab']*w; H=lift(0,ry,zt)[1]                           # roof height in 3D
    rx=lift(D['roofW']+.02,0,zt)[0]; bx=lift(cb+.03,0,1.0)[0]
    zr0,zr1,zw=zt,3.0,3.75
    pil=[(x,y,.95+(zr0-.95)*(y-d)/(H-d)) for x,y in bz((bx,d),('C',(bx-.09,d+.02),(rx+.10,H-.14),(rx+.015,H-.035)),('C',(rx+.005,H-.01),(rx-.01,H),(rx-.05,H)),n=8)]
    gs=lambda s:[(s*x,y,z) for x,y,z in pil[:-3]]+[(s*rx,H,zr0+.12),(s*rx*.97,H+.015,zr1-.15),(s*rx*.97,H-.01,zr1),(s*bx*.97,d-.005,zw)]
    solid(gs(sg))
    g=lambda f,z:(sg*(bx+(rx-bx)*f+.004),d+(H-d)*f,z)
    add('glass',True,[g(.12,1.72),g(.84,2.16),g(.86,2.92),g(.12,3.52)]); add('glass',False,[g(.12,2.45),g(.85,2.45)])
    solid([(rx,H,zr0),(rx*.97,H+.015,zr1),(-rx*.97,H+.015,zr1),(-rx,H,zr0)])          # roof
    rear=pil+[(-x,y,z) for x,y,z in pil[::-1]]
    solid(rear)
    zg=lambda y:.95+(zr0-.95)*max(0,min(1.05,(y-d2)/(ry-d2)))
    # tail: lower body outline from the drawing at z = 0
    r=[p for p in cars.body_high(w=w,hip=1.03 if name!='challenger' else 1.0,shoulder={'camaro':.57,'challenger':.56,'mustang':.60}[name],deck=d,
        roofW=D['roofW'],roofY=D['roofY'],cab=D['cab'],fast=D['fast'])[0] if p[1]<=d+.0101 and p[0]<=1.1]
    r=r[:next((i for i,p in enumerate(r) if p[1]>=d+.009),len(r)-1)+1]
    parts=cars.CARS[name]; tail=[]
    for role,cl,pts,fill in parts:
        ys=[p[1] for p in pts]
        if role=='silhouette' or (role=='body' and len(pts)>80): continue
        if role=='glass': add(role,cl,[lift(x,y,zg(y)) for x,y in pts],fill); continue
        if max(ys)<d+.04: tail.append((role,cl,pts,fill))
    tyres=[t for t in tail if min(p[1] for p in t[2])<.0]; tail=[t for t in tail if t not in tyres]
    for role,cl,pts,fill in tyres: 
        add('silhouette',True,[(x,y,.55) for x,y in pts]); add(role,cl,[(x,y,.55) for x,y in pts])
    solid([(x,y,0) for x,y in r]+[(-x,y,0) for x,y in r[::-1]])
    for role,cl,pts,fill in tail: add(role,cl,[(x,y,0) for x,y in pts],fill)
    return out
