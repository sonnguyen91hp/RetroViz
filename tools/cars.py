# Smooth outline rear views. Normalised: x -1.1..1.1, y 0 (ground) .. 1 (roof).
# Shapes are cubic Bezier paths, sampled into fine polylines for the app.
import math
def bez(p0,p1,p2,p3,n=10):
    out=[]
    for i in range(1,n+1):
        t=i/n; u=1-t
        out.append((u*u*u*p0[0]+3*u*u*t*p1[0]+3*u*t*t*p2[0]+t*t*t*p3[0],
                    u*u*u*p0[1]+3*u*u*t*p1[1]+3*u*t*t*p2[1]+t*t*t*p3[1]))
    return out
def path(start,*segs,n=10):
    """segs: ('L',p) or ('C',c1,c2,p)"""
    pts=[start]; cur=start
    for s in segs:
        if s[0]=='L': pts.append(s[1]); cur=s[1]
        else: pts+=bez(cur,s[1],s[2],s[3],n); cur=s[3]
    return pts
def mx(p): return (-p[0],p[1])
def half_to_full(right):
    """right: points from bottom centre up the right side to top centre; mirror to make a closed outline"""
    left=[mx(p) for p in reversed(right)]
    return right+left[1:-1]
def mirror(pts): return [mx(p) for p in pts][::-1]
def both(role,closed,pts,fill=False): return [(role,closed,pts,fill),(role,closed,mirror(pts),fill)]
def rrect(x0,y0,x1,y1,r):
    r=min(r,(x1-x0)/2,(y1-y0)/2); k=0.55*r
    return path((x0+r,y0),('L',(x1-r,y0)),('C',(x1-r+k,y0),(x1,y0+r-k),(x1,y0+r)),('L',(x1,y1-r)),
                ('C',(x1,y1-r+k),(x1-r+k,y1),(x1-r,y1)),('L',(x0+r,y1)),('C',(x0+r-k,y1),(x0,y1-r+k),(x0,y1-r)),
                ('L',(x0,y0+r)),('C',(x0,y0+r-k),(x0+r-k,y0),(x0+r,y0)),n=4)[:-1]
def oval(cx,cy,rx,ry,n=20): return [(cx+rx*math.cos(2*math.pi*i/n),cy+ry*math.sin(2*math.pi*i/n)) for i in range(n)]

def body(w=1.0, hip=1.0, shoulder=0.58, deck=0.62, roofW=0.40, roofY=0.93, cab=0.62, fast=0.0):
    """Right half of the body outline, bottom centre -> top centre, as one smooth curve."""
    return path((0,0.10),
        ('L',(0.80*w,0.10)),
        ('C',(0.90*w,0.10),(0.97*w,0.14),(0.99*w,0.22)),            # lower corner rounds into the quarter panel
        ('C',(1.01*w,0.30),(1.0*w*hip,0.44),(0.97*w,shoulder-0.03)),  # muscle hip
        ('C',(0.95*w,shoulder+0.02),(0.90*w,deck),(0.80*w,deck)),     # shoulder rolls onto the deck
        ('L',(cab*w+0.04,deck)),
        ('C',(cab*w-0.02,deck+0.01),(roofW+0.10+fast,roofY-0.12),(roofW+0.03,roofY-0.03)),  # sail panel / C-pillar
        ('C',(roofW,roofY),(roofW-0.08,roofY+0.01),(0.25,roofY+0.012)),
        ('L',(0,roofY+0.015)), n=12)
def body_high(w=1.0, hip=1.0, shoulder=0.58, deck=0.62, roofW=0.40, roofY=0.93, cab=0.62, fast=0.0, L=0.09, R=0.085):
    """Seen from a little above: the trunk lid (L tall), the fender tops and the roof (R tall) show.
    Returns (right-half silhouette, extra inner lines)."""
    d2=deck+L; ry=roofY+L
    right=path((0,0.10),
        ('L',(0.80*w,0.10)),
        ('C',(0.90*w,0.10),(0.97*w,0.14),(0.99*w,0.22)),
        ('C',(1.01*w,0.30),(1.0*w*hip,0.44),(0.97*w,shoulder-0.03)),
        ('C',(0.955*w,shoulder+0.01),(0.94*w,deck-0.01),(0.93*w,deck+0.01)),          # rear corner of the deck
        ('C',(0.91*w,deck+0.06),(0.88*w,d2+0.06),(0.81*w,d2+0.13)),                  # fender top runs forward
        ('C',(0.78*w,d2+0.15),(0.72*w,d2+0.155),(cab*w-0.02,d2+0.15)),               # front fender end
        ('C',(cab*w-0.05,d2+0.20),(roofW+0.08+fast,ry-0.10),(roofW+0.03,ry-0.03)),    # C-pillar above the fenders
        ('C',(roofW+0.02,ry+0.02),(roofW-0.01,ry+R-0.02),(roofW-0.04,ry+R)),          # roof side, going away
        ('C',(roofW-0.10,ry+R+0.01),(0.2,ry+R+0.012),(0,ry+R+0.012)), n=12)
    lines=[]
    lines.append(('body',False,path((-0.93*w,deck+0.01),('C',(-0.5*w,deck+0.03),(0.5*w,deck+0.03),(0.93*w,deck+0.01)),n=14),False))   # trunk rear edge
    lines.append(('detail',False,path((-cab*w-0.04,d2),('C',(-0.3,d2+0.012),(0.3,d2+0.012),(cab*w+0.04,d2)),n=12),False))          # trunk front edge
    for sgn in (-1,1):
        cp=path((cab*w+0.04,d2),('C',(cab*w+0.0,d2+0.02),(cab*w-0.02,d2+0.08),(cab*w-0.02,d2+0.15)),n=6)
        lines.append(('body',False,[(sgn*x,y) for x,y in cp],False))                                                       # C-pillar foot
    lines.append(('body',False,path((-(roofW+0.03),ry-0.03),('C',(-(roofW-0.05),ry+0.005),(-0.2,ry+0.012),(0,ry+0.012)),
                                    ('C',(0.2,ry+0.012),(roofW-0.05,ry+0.005),(roofW+0.03,ry-0.03)),n=10),False))          # roof rear edge
    return right, lines
def window(cab=0.62, roofW=0.40, roofY=0.93, deck=0.62, fast=0.0, inset=0.06):
    y0=deck+inset*0.7; y1=roofY-inset*0.9
    xb=cab-0.10; xt=roofW-0.05
    right=path((0,y0),('L',(xb-0.06,y0)),('C',(xb,y0),(xb+0.01,y0+0.03),(xb-0.02,y0+0.07)),
               ('C',(xb-0.08+fast*0.3,y1-0.10),(xt+0.04,y1-0.02),(xt-0.02,y1)),('L',(0,y1+0.005)),n=10)
    return half_to_full(right)
def interior(deck, roofY, inset=0.06):
    """Seen through the rear window: the two front seat backs with headrests, and the mirror."""
    y0=deck+inset*0.7; y1=roofY-inset*0.9; h=y1-y0
    out=[]
    for cxs in (-0.22,0.22):
        w=0.10; top=y0+h*0.50
        back=path((cxs-w,y0),('L',(cxs-w*0.95,top-0.03)),('C',(cxs-w*0.9,top+0.005),(cxs-w*0.5,top+0.01),(cxs,top+0.01)),
                  ('C',(cxs+w*0.5,top+0.01),(cxs+w*0.9,top+0.005),(cxs+w*0.95,top-0.03)),('L',(cxs+w,y0)),n=6)
        out.append(('glass',False,back,False))
        out.append(('glass',True,rrect(cxs-0.05,top+0.025,cxs+0.05,top+0.025+h*0.22,0.02),False))   # headrest
        out.append(('glass',False,[(cxs-0.025,top+0.01),(cxs-0.025,top+0.025)],False))
        out.append(('glass',False,[(cxs+0.025,top+0.01),(cxs+0.025,top+0.025)],False))
    out.append(('glass',False,[(0,y1),(0,y1-h*0.10)],False))                                       # mirror stem
    out.append(('glass',True,rrect(-0.075,y1-h*0.22,0.075,y1-h*0.10,0.02),False))                  # mirror
    return out
def tyres(w=1.0):
    t=path((0.78*w,0.11),('L',(0.79*w,0.03)),('C',(0.79*w,0.0),(0.80*w,-0.02),(0.84*w,-0.02)),('L',(0.97*w,-0.02)),
           ('C',(1.01*w,-0.02),(1.02*w,0.0),(1.02*w,0.04)),('L',(1.015*w,0.13)),n=6)
    return both('detail',False,mirror(t))
def mirrors(w=1.0, y=0.70):
    m=path((0.79*w,y),('C',(0.86*w,y+0.01),(0.95*w,y+0.02),(0.96*w,y+0.06)),('C',(0.97*w,y+0.10),(0.88*w,y+0.10),(0.84*w,y+0.08)),
           ('C',(0.80*w,y+0.06),(0.78*w,y+0.04),(0.77*w,y+0.03)),n=6)
    return both('detail',False,mirror(m))
def bumper(w=1.0,y0=0.24,y1=0.32):
    right=path((0,y0),('L',(0.90*w,y0)),('C',(0.98*w,y0),(1.02*w,y0+0.02),(1.02*w,(y0+y1)/2)),
               ('C',(1.02*w,y1-0.02),(0.98*w,y1),(0.90*w,y1)),('L',(0,y1)),n=6)
    return [('body',True,half_to_full(right),False)]
def valance(w=1.0):
    return [('detail',False,path((-0.70*w,0.10),('C',(-0.66*w,0.17),(-0.5*w,0.20),(-0.3*w,0.20)),('L',(0.3*w,0.20)),
                                  ('C',(0.5*w,0.20),(0.66*w,0.17),(0.70*w,0.10)),n=8),False)]
def exhaust(x,y=0.11,rx=0.055,ry=0.028): return both('detail',True,oval(-x,y,rx,ry,16))

CARS={}
# ---- Camaro style ('69): wide hips, black tail panel with two lamps a side, twin stripes
p=dict(w=1.0,hip=1.03,shoulder=0.57,deck=0.61,roofW=0.40,roofY=0.93,cab=0.63)
r,extra=body_high(**p); sil=half_to_full(r); c=[('silhouette',True,sil,False),('body',True,sil,False)]+extra
c+=[('glass',True,window(cab=0.63,roofW=0.40,roofY=0.93+0.09,deck=0.61+0.09),False)]+interior(0.61+0.09,0.93+0.09)
panel=half_to_full(path((0,0.355),('L',(0.84,0.355)),('C',(0.90,0.355),(0.91,0.37),(0.91,0.40)),('L',(0.905,0.49)),
                         ('C',(0.90,0.52),(0.88,0.53),(0.84,0.53)),('L',(0,0.53)),n=5))
c+=[('detail',True,panel,False)]
for x0,x1 in ((-0.86,-0.62),(-0.57,-0.33)): c+=both('light',True,rrect(x0,0.385,x1,0.50,0.025),True)
c+=[('detail',True,oval(0,0.442,0.05,0.042),False)]
c+=bumper(1.0,0.245,0.325)+[('detail',True,rrect(-0.16,0.13,0.16,0.235,0.015),False)]
c+=tyres()+valance()+exhaust(0.56)
CARS['camaro']=c
# ---- Challenger style ('70): long, flat and wide, full-width lamp bar, ducktail
p=dict(w=1.04,hip=1.0,shoulder=0.56,deck=0.595,roofW=0.44,roofY=0.90,cab=0.66)
r,extra=body_high(**p); sil=half_to_full(r); c=[('silhouette',True,sil,False),('body',True,sil,False)]+extra
c+=[('glass',True,window(cab=0.68,roofW=0.44,roofY=0.90+0.09,deck=0.595+0.09),False)]+interior(0.595+0.09,0.90+0.09)
c+=[('light',True,rrect(-0.94,0.38,-0.14,0.49,0.03),True),('light',True,rrect(0.14,0.38,0.94,0.49,0.03),True)]
c+=[('detail',True,rrect(-0.13,0.38,0.13,0.49,0.02),False)]
for x in (-0.54,-0.34,0.34,0.54): c+=[('light',False,[(x,0.385),(x,0.485)],False)]
c+=bumper(1.04,0.255,0.335)+[('detail',True,rrect(-0.165,0.13,0.165,0.24,0.015),False)]
c+=tyres(1.04)+valance(1.04)+both('detail',True,rrect(-0.70,0.085,-0.55,0.13,0.02))
CARS['challenger']=c
# ---- Mustang style ('67 fastback): narrower, sloped roof, concave panel, three vertical lamps a side
p=dict(w=0.98,hip=1.03,shoulder=0.60,deck=0.635,roofW=0.38,roofY=0.92,cab=0.58,fast=0.06)
r,extra=body_high(**p); sil=half_to_full(r); c=[('silhouette',True,sil,False),('body',True,sil,False)]+extra
c+=[('glass',True,window(cab=0.58,roofW=0.38,roofY=0.92+0.09,deck=0.635+0.09,fast=0.06,inset=0.08),False)]+interior(0.635+0.09,0.92+0.09,0.08)
panel=half_to_full(path((0,0.345),('L',(0.80,0.345)),('C',(0.86,0.345),(0.88,0.36),(0.88,0.40)),('L',(0.875,0.50)),
                         ('C',(0.87,0.54),(0.84,0.55),(0.78,0.545)),('C',(0.5,0.53),(0.2,0.525),(0,0.525)),n=6))
c+=[('detail',True,panel,False)]
for k in range(3):
    x0=-0.80+k*0.13; c+=both('light',True,rrect(x0,0.37,x0+0.095,0.505,0.03),True)
c+=[('detail',True,oval(0,0.44,0.065,0.06,24),False),('detail',True,oval(0,0.44,0.035,0.032,16),False)]
c+=bumper(0.98,0.245,0.31)+[('detail',True,rrect(-0.155,0.13,0.155,0.232,0.015),False)]
c+=tyres(0.98)+valance(0.98)+exhaust(0.6)
CARS['mustang']=c
