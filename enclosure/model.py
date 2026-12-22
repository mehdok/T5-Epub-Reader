"""LilyGO non-touch reader enclosure. Millimetres, front towards +Z, USB at -Y."""
from pathlib import Path
import sys
import cadquery as cq
import trimesh

OUT = Path(__file__).parent / "prototype"
OUT.mkdir(exist_ok=True)
W, H, R = 70, 134, 7
SEAM, SEAT, LIP, TOP = 11, 16, 19.9, 22
PCB_W, PCB_H = 63.12, 118.12
POCKET_W, POCKET_H = PCB_W + 1.6, PCB_H + 1.6
SCREEN_Y, WINDOW_W, WINDOW_H = -3, 60.8, 106.6
USB_X = PCB_W/2 - 23.74
BUTTON_Y = [v - PCB_H/2 for v in (30.84, 40.14, 48.51)]
SD_Y = 60.96 - PCB_H/2
WHEEL_Y = 22
SLIM = "--slim" in sys.argv
PACK_W, PACK_H, PACK_T = (30,48,6) if SLIM else (34,50,10)
PACK_X, PACK_Y = -4, 12
BASE = 1 if SLIM else -3
FLOOR = BASE + 2.4
XY = cq.Workplane("XY")

def block(x,y,z,w,h,d,r=0):
    b = XY.box(w,h,d,centered=(True,True,False)).translate((x,y,z))
    return b.edges("|Z").fillet(r) if r else b

def pin(x,y,z,d,h):
    return XY.circle(d/2).extrude(h).translate((x,y,z))

def side_slot(y,z,w,h,r):
    return (cq.Workplane("YZ").box(w,h,12).edges("|X").fillet(r)
            .translate((34,y,z)))

def shell(front):
    a,b = (SEAM,TOP) if front else (BASE,SEAM)
    s = block(0,0,a,W,H,b-a,R)
    s = s.edges(">Z" if front else "<Z").fillet(1.7 if front else .95)
    s = s.edges("<Z" if front else ">Z").chamfer(.25)
    return s.cut(block(0,0,SEAM-1 if front else FLOOR,POCKET_W,POCKET_H,
                       LIP-SEAM+1 if front else SEAM-FLOOR+1,1))

front = shell(True)
back = shell(False)
front = front.cut(block(0,SCREEN_Y,LIP-1,WINDOW_W,WINDOW_H,6,1.5))
# Soften the viewing edge without narrowing the opening.
zone = cq.selectors.BoxSelector((-31,-57,TOP-.01),(31,52,TOP+.01))
front = front.edges(zone).chamfer(.8)
# Recessed book-spine mark on the wider end of the bezel.
for x,h,angle in [(-3,4,0),(0,5,0),(3,4,-18)]:
    mark = block(0,0,TOP-.85,1.25,h,2,.48).rotate((0,0,0),(0,0,1),angle)
    front = front.cut(mark.translate((x,58,0)))

# Four screw heads enter from the rear. The joint bottoms out on the
# perimeter, independently of the display. Pilot diameter needs a coupon test.
for sx in (-1,1):
    for sy in (-1,1):
        x,y = sx*28,sy*63.4
        front = front.cut(pin(x,y,SEAM-1,1.65,8))
        back = back.cut(pin(x,y,BASE-1,2.6,SEAM-BASE+2)).cut(pin(x,y,BASE-1,4.7,SEAM-BASE-1.6))
        # Isolated supports at the bare corners of the PCB, no glass clamps.
        back = back.union(block(29.4*sx,56*sy,FLOOR-.2,4.2,5,SEAT-FLOOR+.2,.7))

# Openings are intentionally generous around the plug overmould and TF card.
usb = cq.Workplane("XZ").box(15,8.6,14).edges("|Y").fillet(1.5).translate((USB_X,-64,14.4))
front,back = front.cut(usb),back.cut(usb)
front = front.cut(side_slot(SD_Y,14.9,18,4.8,1.2))
for y in BUTTON_Y:
    front = front.cut(side_slot(y,14.8,6.4,5,1.6))

# Four short corner fences leave lead exits and do not clamp the pouch.
for sx in (-1,1):
    for sy in (-1,1):
        x,y = PACK_X+sx*(PACK_W/2+1.6), PACK_Y+sy*(PACK_H/2+1.6)
        back = back.union(block(x,y-4*sy,FLOOR-.1,1.6,9.6,2.6,.5))
        back = back.union(block(x-4*sx,y,FLOOR-.1,9.6,1.6,2.6,.5))

# Wheel rests on a thin insulating carrier taped to this plinth.
# The guide rails have an open centre at the solder end for the four leads.
back = back.cut(side_slot(WHEEL_Y,6.88,17,5.7,1.8))
back = back.union(block(28.1,WHEEL_Y,FLOOR-.1,9,15.8,4.65-FLOOR,.6))
for sy in (-1,1):
    back = back.union(block(27.5,WHEEL_Y+sy*7.5,FLOOR-.1,6.6,1.6,8.6-FLOOR,.5))
    back = back.union(block(23.9,WHEEL_Y+sy*5.5,FLOOR-.1,1.6,4.6,8.6-FLOOR,.5))

# Shallow flutes leave at least 1.55 mm of material beneath the pack.
for i in range(-4,5):
    back = back.cut(block(0,4.2*i,BASE-1,40-2*abs(i),1.8,1.85,.85))

def export(name,part):
    solid = part.val()
    assert solid.isValid() and len(solid.Solids()) == 1, name
    cq.exporters.export(part, str(OUT/(name+'.step')))
    stl = OUT/(name+'.stl')
    cq.exporters.export(part,str(stl),tolerance=.025,angularTolerance=.12)
    mesh = trimesh.load(stl)
    assert mesh.is_volume and mesh.is_watertight, name
    print(name, mesh.extents.round(3), len(mesh.faces), round(mesh.volume/1000,1),'cm3')

if __name__ == '__main__':
    assert front.val().intersect(back.val()).Volume() < 1e-5
    for part in (front,back):
        for ref in (block(0,0,SEAT,PCB_W,PCB_H,3.3),
                    block(PACK_X,PACK_Y,FLOOR+.3,PACK_W,PACK_H,PACK_T)):
            assert part.val().intersect(ref.val()).Volume() < 1e-5
    if not SLIM: export('01-bezel',front)
    export('02-tray-1000' if SLIM else '02-tray-2000',back)
