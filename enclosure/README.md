# T5 non-touch enclosure · fit prototype 01

A rounded two-piece enclosure for the LilyGO T5 4.7-inch S3 reader. The front has a chamfered screen opening and three recessed book spines. The back has a ribbed grip, four recessed screws, a right-hand wheel cradle and a battery pocket. The battery size changes the tray depth. The bezel stays the same.

| Assembled, slim tray | Inside, PCB removed |
|---|---|
| ![Reader with right-hand thumbwheel](preview.png) | ![Slim battery and wheel positions](inside.png) |

**Check the fit before ordering.** This is an unprinted prototype. The render shows example colours, a simplified board and switch, and the existing firmware preview. The orange wheel represents the physical switch. Wiring, adhesive, and component heights are omitted.

## Choose two parts

Use one [front bezel STL](prototype/01-bezel.stl) and one tray. The bezel measures 70 × 134 × 11 mm. The tray includes four supports that nest inside the bezel, so individual heights overlap.

| Wrapped pack | Tray | STL size in mm | Assembled body in mm |
|---|---|---|---|
| 1000 mAh · 30 × 48 × 6 mm | [Slim STL](prototype/02-tray-1000.stl) | 70 × 134 × 15 | 70 × 134 × 21 |
| 2000 mAh · 34 × 50 × 10 mm | [Deep STL](prototype/02-tray-2000.stl) | 70 × 134 × 19 | 70 × 134 × 25 |

The dimensions exclude the exposed wheel. Editable solids are available for the [bezel](prototype/01-bezel.step), [slim tray](prototype/02-tray-1000.step) and [deep tray](prototype/02-tray-2000.step).

## Check before printing

1. Print the [A4 fit sheet](fit-check.pdf) at actual size. Verify the 50 mm scale bar. Cut out the aperture away from the board. Align the dashed outline over the board, screen facing you and USB down. Check all four edges of the active display, the button order and the side of the card slot. The sheet assumes USB down in firmware portrait mode.
2. Compare the board with the [LilyGO S3 drawing](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/shell/EPD47-S3.dxf). Its outline is approximately 63.12 × 118.12 mm. The pocket allows 0.8 mm per side. The [ED047TC1 drawing, page 5](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/datasheet/ED047TC1.pdf) gives a 58.32 × 103.68 mm active area. The 60.8 × 106.6 opening assumes its centre lies 3 mm toward USB from the board centre. Actual bonding position and board revision need checking.
3. Check that the four 4.2 × 5 mm supports at x = ±29.4 and y = ±56 mm touch bare PCB only. Check the folded display cable. Allow clearance within the 3.9 mm gap between the PCB underside and bezel underside. Attach the board on its bare corners with thin insulating adhesive if needed. Avoid loading the glass.
4. With the PCB underside as zero, the USB opening spans 2.7 mm above to 5.9 mm below it. Check the plug body fits the 15 × 8.6 mm opening and reaches through the recessed end. The side cutouts give direct access to the three switches and microSD. Check actuator direction and card removal travel. A recessed switch may need a blunt plastic tool.
5. The battery is centred 4 mm left and 12 mm above the board centre. Both trays leave 6.3 mm between the nominal pack top and PCB underside with 0.3 mm mounting tape. This space must accommodate components, insulation, leads and the pack manufacturer's expansion allowance. Check the pack with a cardboard dummy first. Keep wiring clear of the seam. Never use the screws to compress a pouch or display. See the [pouch cell design guidance](https://www.elektronik.ropla.eu/pdf/stock/vmb/dokumentacja/cellpac-lite-technical-handbook.pdf#page=37).
6. The wheel is centred 22 mm above board centre on the right, with a 17 × 5.7 mm side opening. The cradle assumes the seller's 14.3 × 12.1 × 2.5 mm switch and a thin insulating carrier roughly 8 × 12 mm, about 1 mm thick including adhesive. Secure the fixed body on the carrier and bond it to the shelf. Keep the rim free for rotation and inward travel. Route the [four wires](../docs/THUMBWHEEL.md) through the gap between the stops, adding strain relief to the stationary carrier. Verify the solder pads, contact C and actual movement before fixing the carrier.

## Ordering and assembly

After confirming the dimensions, upload the two STL files separately to [JLC3DP MJF](https://jlc3dp.com/3d-printing/multi-jet-fusion/) for a quote. Select PA12-HP nylon and one copy of each. Confirm millimetres and the bounding boxes above. Leave scaling at 100%. The dark colour in the render is illustrative. Review the supplier's tolerance, warping and wall warnings, especially at the screw recesses, narrow bridges and display rim. Request one prototype set before ordering multiples.

The intended hardware is four M2 × 8 mm thread-forming screws for plastic with heads under 4.7 mm diameter. The tray has 2.6 mm clearance bores with recessed heads. The bezel has 1.65 mm diameter blind pilots 7 mm deep for about 5.4 mm of engagement. Match pilots to the chosen screw and printed nylon before assembly. Test the fasteners on empty shells first. Seat the board on the four pads and confirm both halves meet freely before tightening by hand. This is a serviceable enclosure with open ports, without a waterproof seal.

## Source and validation

Run these commands from the repository root in an isolated Python 3.11 environment. Both variants use the same coordinate system. Positive Z faces the reader and positive Y points away from USB.

```sh
python -m pip install cadquery==2.5.2 cadquery-ocp==7.7.2 trimesh==5.2.6 reportlab==5.2.0
python enclosure/model.py
python enclosure/model.py --slim
python enclosure/template.py
blender -b --factory-startup --python-exit-code 1 -P enclosure/scene.py
```

[model.py](model.py) generates the exact CAD solids and STL meshes, validates solid count and mesh closure, and checks for overlap between the shells and nominal rectangular board and pack envelopes. It does not simulate connectors, wires, motion or manufacturing tolerances. [template.py](template.py) and [scene.py](scene.py) use nominal dimensions for this revision. Update them when resizing. The Blender script targets Blender 2.82 and generates a local `reader.blend` with the slim assembly and two renders. Only the two parts in the Print collection are printable. The STEP solids are the preferred starting point for mechanical changes.
