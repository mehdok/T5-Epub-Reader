"""Generate an actual-size A4 mechanical check sheet with ReportLab."""
from pathlib import Path
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.units import mm
from reportlab.lib.pagesizes import A4
from reportlab.lib.colors import HexColor

c=Canvas(str(Path(__file__).with_name("fit-check.pdf")),pagesize=A4)
c.setTitle("T5 / 4.7 S3   |   Physical fit check")
c.scale(mm,mm)
ink="#173239"
accent="#B54313"
grey="#516669"
def label(x,y,t,size=9,col=ink,bold=False):
    c.setFont("Helvetica-Bold" if bold else "Helvetica",size/mm)
    c.setFillColor(HexColor(col))
    c.drawString(x,y,t)
def box(x,y,w,h,r=0,col=ink,dash=False):
    c.setStrokeColor(HexColor(col))
    c.setDash([1,1] if dash else [])
    c.setLineWidth(.25)
    c.roundRect(x-w/2,y-h/2,w,h,r)
def line(x,y,x1,y1,col=ink):
    c.setDash([])
    c.setStrokeColor(HexColor(col))
    c.setLineWidth(.22)
    c.line(x,y,x1,y1)
label(16,278,"T5   /   4.7 S3      +      PROTOTYPE  01",10,accent,True)
label(16,264,"Check the fit before ordering",22,ink,True)
label(16,254,"Print A4 at 100% or Actual size. Disable Fit to page. Measure the scale bar first.",10)
line(16,244,66,244)
for x in range(16,67,10): line(x,242,x,246)
label(70,243,"50 mm",9,accent,True)
label(16,230,"01    FRONT     /     USB DOWN",9,ink,True)
label(119,230,"02    OPEN TRAY     /     FRONT OFF",9,ink,True)
for x in [51,154]:
    box(x,155,70,134,7)
    box(x,155,63.12,118.12,0,grey,True)
    box(x+7.82,91.98,15,7.96,1,accent)
    for y,h in [(30.84,6.4),(40.14,6.4),(48.51,6.4),(60.96,18),(81.06,17)]:
        box(x+33.25,95.94+y,3.5,h,.5,accent)
for n,y in [('RST',30.84),('IO00',40.14),('IO21',48.51),('SD',60.96),('Wheel',81.06)]:
    line(86,95.94+y,90,95.94+y,accent)
    label(92,94.9+y,n,8,accent,True)
box(51,152,60.8,106.6,1.5,accent)
box(51,152,58.32,103.68,0,grey,True)
label(30,156,"Cut out the orange window",9,ink,True)
label(32,150,"60.8 x 106.6 mm opening",8)
label(27,144,"Dashed inner line = active display",8)
for sx in [-1,1]:
    for sy in [-1,1]:
        c.circle(154+28*sx,155+63.4,2.35)
        box(154+29.4*sx,155+56*sy,4.2,5,.7,accent)
box(150,167,34,50,1,accent)
box(150,167,30,48,1,grey,True)
box(184.5,177,12.1,14.3,1,accent)
label(140,173,"2000 mAh",9,accent,True)
label(140,168,"34 x 50 x 10",8)
label(140,161,"1000 mAh",9,grey,True)
label(140,156,"30 x 48 x 6",8)
label(126,127,"Check connector and wire clearance",8)
label(126,122,"above and beside the battery.",8)
for x in [51,154]: label(x+3.6,83,"USB-C",8,accent,True)
label(16,71,"03    MEASURE ON THE PHYSICAL BOARD",10,ink,True)
for i,t in enumerate([
    "Align the dashed PCB outline (63.12 x 118.12 mm). Confirm the screen is centred in the cutout.",
    "From the USB end of the PCB, check button centres at 30.84, 40.14 and 48.51 mm.",
    "Check the microSD centre at 60.96 mm and USB centre 23.74 mm from the right PCB edge.",
    "The PCB underside to screen face must fit the 3.9 mm seat gap with clearance. Check all four pads.",
    "Verify the battery, plug, wires and wheel using the actual parts. Measure the tallest rear components.",
    "Allow room for the pack without squeezing it. Stop if the parts rock, bind or load the glass."]):
    label(16,62-7*i,str(i+1).zfill(2),9,accent,True)
    label(25,62-7*i,t,9)
line(16,21,194,21)
label(16,14,"DIMENSIONS IN MM    /    PROJECTED OUTLINES ONLY    /    VERIFY ON HARDWARE",8,grey,True)
c.save()
