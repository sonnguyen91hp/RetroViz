# Outline rear views, normalised: x -1.1..1.1, y 0 (ground) .. 1 (roof). Roles: body, light, detail, glass
import math
def rect(x0,y0,x1,y1): return [(x0,y0),(x1,y0),(x1,y1),(x0,y1)]
def oval(cx,cy,rx,ry,n=14): return [(cx+rx*math.cos(2*math.pi*i/n),cy+ry*math.sin(2*math.pi*i/n)) for i in range(n)]
def mirror(pts): return [(-x,y) for x,y in pts][::-1]
def both(role,closed,pts,fill=False): return [(role,closed,pts,fill),(role,closed,mirror(pts),fill)]
def tyres(): return both('detail',False,[(-0.80,0.13),(-0.80,-0.02),(-1.04,-0.02),(-1.04,0.13)])
CARS={}
# Camaro style: wide body, black tail panel with twin rectangular lamps a side, bumblebee stripes
c=[]
sil=[(-1.0,0.12),(1.0,0.12),(1.02,0.30),(0.98,0.55),(0.92,0.60),(0.62,0.60),(0.46,0.93),(-0.46,0.93),(-0.62,0.60),(-0.92,0.60),(-0.98,0.55),(-1.02,0.30)]
c+=[('silhouette',True,sil,False),('body',True,sil,False)]
c+=[('body',False,[(-0.92,0.60),(0.92,0.60)],False)]
c+=[('glass',True,[(-0.52,0.645),(0.52,0.645),(0.40,0.885),(-0.40,0.885)],False)]
c+=[('detail',True,rect(-0.90,0.36,0.90,0.53),False)]
for x0,x1 in ((-0.86,-0.62),(-0.58,-0.34)): c+=both('light',True,rect(x0,0.39,x1,0.50),True)
c+=[('detail',True,oval(0,0.445,0.055,0.045),False)]
c+=[('body',True,rect(-1.02,0.25,1.02,0.33),False)]
c+=[('detail',True,rect(-0.17,0.13,0.17,0.24),False)]
for x0,x1 in ((-0.17,-0.07),(0.07,0.17)):
    c+=[('detail',True,rect(x0,0.53,x1,0.60),False),('detail',True,[(x0*0.78,0.885),(x1*0.78,0.885),(x1*0.72,0.93),(x0*0.72,0.93)],False)]
c+=tyres()+both('detail',True,oval(-0.56,0.09,0.06,0.03))
CARS['camaro']=c
# Challenger style: boxy and wide, one full-width tail-light bar with a centre panel
c=[]
sil=[(-1.04,0.12),(1.04,0.12),(1.05,0.34),(1.01,0.57),(0.97,0.60),(0.66,0.60),(0.50,0.90),(-0.50,0.90),(-0.66,0.60),(-0.97,0.60),(-1.01,0.57),(-1.05,0.34)]
c+=[('silhouette',True,sil,False),('body',True,sil,False)]
c+=[('body',False,[(-1.01,0.57),(1.01,0.57)],False)]
c+=[('glass',True,[(-0.56,0.64),(0.56,0.64),(0.44,0.86),(-0.44,0.86)],False)]
c+=[('light',True,rect(-0.93,0.38,-0.13,0.49),True),('light',True,rect(0.13,0.38,0.93,0.49),True)]
c+=[('detail',True,rect(-0.13,0.38,0.13,0.49),False)]
for x in (-0.53,-0.33,0.33,0.53): c+=[('light',False,[(x,0.38),(x,0.49)],False)]
c+=[('body',True,rect(-1.05,0.26,1.05,0.34),False)]
c+=[('detail',True,rect(-0.17,0.13,0.17,0.245),False)]
c+=tyres()+both('detail',True,rect(-0.68,0.07,-0.54,0.115))
CARS['challenger']=c
# Mustang style: fastback, recessed tail panel with three vertical lamps a side, round centre cap
c=[]
sil=[(-0.98,0.12),(0.98,0.12),(1.0,0.30),(0.96,0.54),(0.88,0.62),(0.60,0.62),(0.42,0.92),(-0.42,0.92),(-0.60,0.62),(-0.88,0.62),(-0.96,0.54),(-1.0,0.30)]
c+=[('silhouette',True,sil,False),('body',True,sil,False)]
c+=[('body',False,[(-0.88,0.62),(0.88,0.62)],False)]
c+=[('glass',True,[(-0.48,0.665),(0.48,0.665),(0.36,0.845),(-0.36,0.845)],False)]
c+=[('detail',True,[(-0.86,0.34),(0.86,0.34),(0.84,0.54),(-0.84,0.54)],False)]
for k in range(3):
    x0=-0.80+k*0.13; c+=both('light',True,rect(x0,0.37,x0+0.09,0.51),True)
c+=[('detail',True,oval(0,0.44,0.065,0.06),False)]
c+=[('body',True,rect(-1.0,0.25,1.0,0.31),False)]
c+=[('detail',True,rect(-0.16,0.13,0.16,0.235),False)]
c+=tyres()+both('detail',True,oval(-0.6,0.09,0.06,0.03))
CARS['mustang']=c
