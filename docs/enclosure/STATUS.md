# Enclosure status

## Current revision

The current design is **prototype V3** in `enclosure/prototype_v3/`. It is a
retro TV enclosure for an ESP32-2432S028 CYD, with a flush screen, separate
black decorative knobs, separate gray antennas, a removable vented back, and a
rear USB-C cable opening. The enclosure has no lettering and no visible front
screws.

V3 replaces the V2 nut pockets with blind threads printed directly into the
four PCB supports and four back-cover posts. The user reports that these threads
tighten successfully. The newest screw-head variant replaces the slipping Allen
socket with a wide straight slot and six exterior flats; that head has passed
CAD/mesh checks but has not yet been physically tested.

The first complete physical prototype was V2 and fit well overall. V3 preserves
the accepted enclosure, screen, knob, antenna, vent and cable layout while
changing the fastener system.

## Design and slicing tools

- Parametric CAD: **OpenSCAD** (millimeters).
- Slicer: **Bambu Studio**.
- Printer: **Bambu Lab P1S without AMS**.
- Installed/assumed nozzle: **0.4 mm**.
- Material used/planned: ordinary **PLA**; body color is user choice, knobs are
  black, and antennas are gray.

## Confirmed geometry

- PCB: 86 x 50.5 mm.
- Mount spacing: 78.5 x 42 mm; nominal hole diameter 3.2 mm.
- Front glass projects 4 mm above the PCB; the V3 supports keep it flush with
  the enclosure front.
- Full display-face opening: 70.4 x 50.9 mm, including clearance.
- Body: 132 x 80 x 40 mm, excluding feet and antenna dome extensions.
- Knob-center layout gives equal 12.9 mm gaps between screen/knob and
  knob/right edge.
- USB-C center is 24 mm above the PCB bottom.
- Rear cable pass-through: 13.4 x 8.4 mm.
- PCB screws: M3 x 4 mm; about 3 mm enters a 3.4 mm-deep blind thread.
- Back screws: M3 x 10 mm; about 7.6 mm enters an 8.2 mm-deep blind thread.
- Printed thread: right-handed, 0.5 mm pitch, 2.88 mm screw major diameter.

## Print settings

All parts remain at 100% scale and in their exported orientation. Do not mirror
them in Bambu Studio.

- General body/back starting profile: PLA, 0.4 mm nozzle, 0.20 mm layers,
  4 walls, 5 top/bottom layers, and about 15% infill.
- Threaded coupon and printed screws: 100% infill. The user has sliced the V3
  housing at 0.08 mm Extra Fine. Fine 0.08-0.10 mm layers preserve the 0.5 mm
  thread better; 0.20 mm gives only 2.5 layers per thread turn and must be
  proven on the coupon before committing to a housing.
- Housing orientation: front face down, cavity up. Manually paint supports only
  beneath the lower outside curves of the two antenna half-spheres. Keep
  supports out of threaded holes, antenna/knob sockets and the screen opening.
- Back cover: exterior flat face down; no supports.
- Knobs: faces down, pegs up; no supports.
- Antennas: supplied lying on their flat undersides; no supports; a brim may help.
- Screws: heads on the bed, shafts upward; no supports, 100% infill. Use the
  layer setting that successfully produced the current threads.

## Fit issues and resolutions

1. An early screen test placed 8 mm rails over the flush top and bottom edges,
   hiding display area. The accepted opening now exposes the full 50.5 mm height.
2. The first full case left too much space on the knob side. V2 narrowed the
   body to 132 mm and equalized the gaps around the knobs.
3. Antenna bases were originally cylindrical and near the edges. They are now
   centered half-spheres on top of the TV.
4. The original 13.4 x 5.4 mm rear cable hole was 3 mm too short. It is now
   13.4 x 8.4 mm; width and center are unchanged.
5. Nut-backed screws did not retain the PCB well. Printed-nut trials included
   2.4 mm (too thick), 1.4 mm (loose), 1.7 mm and 2.0 mm. V3 abandons nuts and
   prints threads directly into the housing.
6. The integrated threads now tighten well, but the original printed screws'
   small Allen sockets slipped. The current optional screw head has a 4.2 x
   1.0 x 1.2 mm straight screwdriver slot and a six-flat exterior.
7. In Bambu Studio, the threaded hole can look like stacked circular rings when
   all layers are displayed. That is the helical wall shown as many horizontal
   slices. White marks are seam/start-stop indicators, not missing geometry.

## Verification state

- V3 housing, coupon, spacers and reused accessories pass closed-manifold,
  winding, connected-body, positive-volume, dimension and bed-placement checks.
- Exported V3 holes pass automated pitch, right-hand direction and blind-depth
  checks.
- The back cover, knobs and antennas in V3 are byte-for-byte copies of the
  accepted V2 exports.
- The slotted-head screw shafts match the successful original shafts in the
  sampled mesh checks; only their heads changed.
- Remaining physical unknowns: slotted-head screwdriver fit and durability,
  repeated thread wear, full V3 assembly retention, cable bend/strain relief,
  and enclosed operating temperature.

## Immediate next steps

1. Print one `prototype_v3/slotted_screws/test_screw.stl` and test it gently in
   the existing threaded coupon with the thick spacer.
2. If the straight slot resists slipping, print the four short PCB screws and
   four long back screws. Never use the 10 mm screws on the PCB.
3. Before a full housing print, inspect several individual sliced layers of a
   threaded hole and verify the helix advances around the hole.
4. Assemble V3, verify that all four PCB corners clamp without bending the board,
   confirm the glass remains flush, then test back-cover retention.
5. Run the enclosed electronics while monitoring temperature and keeping both
   rear vent banks clear. Confirm the USB-C cable bends naturally and is not
   forced by the back cover.
