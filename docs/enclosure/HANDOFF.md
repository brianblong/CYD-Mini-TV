# Enclosure handoff

This document is the working guide for continuing the mini-TV enclosure on a
new setup. Read `STATUS.md` first for the current physical state and open issues.

## Toolchain

The design was created parametrically in **OpenSCAD**, using millimeters. STL
files are sliced in **Bambu Studio** for a **Bambu Lab P1S without AMS**, normally
with a 0.4 mm nozzle and PLA. On the previous Windows setup, OpenSCAD's command
line executable was:

`C:\Program Files (x86)\OpenSCAD\openscad.com`

The PowerShell build scripts accept alternate OpenSCAD/Python paths, so update
their parameters rather than hard-coding a new machine path into the models.

## What is source and what is generated

### Shared and historical source

- `enclosure/cyd_dimensions.scad` — shared measured PCB dimensions used by the
  fitted enclosure.
- `enclosure/cyd_alignment_test.scad` — editable early board/hole gauge.
- `enclosure/cyd_reference.scad` — editable board reference model.
- `enclosure/retro_tv_concept.scad` — early styling concept, not the fitted case.
- `enclosure/prototype_v1/mini_tv.scad` — V1 fitted enclosure source, retained
  for history.
- `enclosure/prototype_v2/mini_tv.scad` — V2 nut-based enclosure source.
- `enclosure/prototype_v2/experimental_screws/printed_screws.scad` — original
  working screw shaft/thread source. V3 imports its thread modules.
- `enclosure/prototype_v2/experimental_screws/printed_nuts.scad` — abandoned
  printed-nut experiment, retained for history.

### Current V3 source

- `enclosure/prototype_v3/mini_tv.scad` — authoritative enclosure source.
  It contains the housing with integrated threads and the thread-fit coupon.
- `enclosure/prototype_v3/slotted_screws/screws.scad` — authoritative current
  screw-head source; it imports the successful V2 thread shaft unchanged.
- `enclosure/prototype_v3/preview_housing.scad` — fast viewer that imports the
  generated housing STL; it is not the editable enclosure geometry.
- `build.ps1` files — export/rebuild entry points.
- `finish_meshes.py`, `verify_meshes.py`, `verify_threads.py`, and the screw
  verification scripts — generation cleanup and validation helpers, not CAD.

### Generated exports

All `.stl` and `.png` files under `enclosure/` are generated/reference outputs,
not the authoritative editable geometry. Do not repair an STL and then expect
the change to survive a rebuild; modify the relevant `.scad` source instead.

The current printable exports are:

| File | Purpose | Status |
| --- | --- | --- |
| `prototype_v3/housing.stl` | Main case with integrated threads | Current |
| `prototype_v3/back_cover.stl` | Vented back, 13.4 x 8.4 cable opening | Current; copied from V2 |
| `prototype_v3/knobs.stl` | Two decorative knobs | Current; copied from V2 |
| `prototype_v3/antennas.stl` | Two decorative antennas | Current; copied from V2 |
| `prototype_v3/fit_coupon.stl` | Short PCB and tall back threaded test posts | Test before housing |
| `prototype_v3/test_spacers.stl` | 1 mm PCB and 2.4 mm back stand-ins | Coupon test only |
| `prototype_v3/slotted_screws/test_screw.stl` | One 10 mm slotted-head trial | Test next |
| `prototype_v3/slotted_screws/pcb_screws_m3x4.stl` | Four short PCB screws | Current, head untested |
| `prototype_v3/slotted_screws/back_screws_m3x10.stl` | Four back screws | Current, head untested |

Older V1/V2 STLs, alignment tests, nut experiments and original Allen-head
screws are historical or diagnostic exports. Preserve them for comparison, but
do not use them as the starting point for the next enclosure revision.

## Rebuilding on a new Windows setup

1. Install OpenSCAD and Python, then open the repository root in VS Code.
2. In PowerShell, run `enclosure/prototype_v3/build.ps1`, supplying `-OpenSCAD`
   and `-Python` if the installed paths differ. A housing export is detailed and
   previously took roughly seven minutes.
3. Run `enclosure/prototype_v3/slotted_screws/build.ps1` to rebuild the current
   screws.
4. Treat any validation-script failure as a real handoff blocker. The scripts
   check mesh topology/dimensions and, critically, thread direction and depth.
5. Open the exports in Bambu Studio at 100% scale. Do not mirror them: the source
   already compensates for front-down print orientation and handed threads.

The OpenSCAD construction view uses X right and Y up when seen from the screen
side, with depth toward the rear. Export transforms account for the physical
front-down print. The V3 threaded-hole cutter is deliberately pre-mirrored so
the final printed holes remain right-handed.

## Printing

Use the P1S, actual 0.4 mm nozzle profile and ordinary PLA. The project has no
AMS-dependent parts: print the body/back in the chosen body color, knobs in
black and antennas in gray as separate jobs.

For the housing/back, start with 0.20 mm layers, 4 walls, 5 top/bottom layers
and 15% infill. Because the integrated thread pitch is only 0.5 mm, prove any
layer height on `fit_coupon.stl` before printing the housing. The last Bambu
Studio housing screenshot used the 0.08 mm Extra Fine preset; 0.08-0.10 mm is
the safer range for thread definition. Use 100% infill for the coupon, spacers
and screws.

Orient and support parts as exported:

- Housing: front down/cavity up. Paint local support only below the two antenna
  dome undersides. Exclude all threaded holes and sockets from support.
- Back: exterior down; no support.
- Knobs: faces down/pegs up; no support.
- Antennas: flat undersides down; no support; optional brim.
- Screws: heads down/shafts up; no support.

In Bambu Studio Preview, all layers displayed simultaneously make the internal
helix resemble concentric rings. Move the lower vertical layer-range handle up
to view one or a few layers and confirm that the thread edge advances around the
hole. The optional white dots are seam markers and may move around a helical wall.

## Assembly constraints

- Insert the PCB from the rear with USB-C on the knob/right side when viewed
  from the front.
- Use four 4 mm screws for the PCB. Use four 10 mm screws only for the back.
- V3 uses no nuts and no test spacers in the assembled enclosure.
- Tighten by hand only until snug. The glass is supported by PCB standoffs and
  should remain flush; do not use screw force to pull a misaligned board flat.
- Feed the connector through the enlarged rear opening and let the cable follow
  a natural bend. Use the two back slots for loose strain relief.
- BOOT/RESET and microSD access require removing the back in this prototype.

## Known history that should guide changes

- Physical measurements override generic CYD drawings because ESP32-2432S028
  revisions differ. This board has both USB-C and micro-USB.
- The accepted PCB is 86 x 50.5 mm with 78.5 x 42 mm hole spacing. The display
  is flush at its top and bottom; never reintroduce a bezel that covers those
  edges.
- Keep the body width at 132 mm unless intentionally revisiting the accepted
  equal 12.9 mm knob spacing.
- Keep the cable opening at least 13.4 x 8.4 mm. The earlier 5.4 mm height failed
  physically.
- Do not restore the side-loaded nut pockets without a new retention design.
  They led to weak PCB clamping and several printed-nut thickness trials.
- Preserve the working V3 shaft/thread geometry. The reported remaining screw
  problem was the Allen drive stripping, so the newest revision changes the
  head only.

## Next engineer/operator checklist

1. Print and physically test the slotted `test_screw.stl` with a correctly sized
   flat screwdriver in the V3 coupon.
2. Record whether the slot strips, whether the six outside flats help, and how
   many tighten/remove cycles the printed threads tolerate.
3. If successful, print both four-screw sets and assemble the enclosure. Verify
   even PCB clamping, no board flex, flush glass and secure back retention.
4. Confirm the cable passes through without forcing the cover and secure it
   loosely with a cable tie.
5. Perform an enclosed temperature run with both vent banks unobstructed.
6. Update `STATUS.md`, the V3 README and validation notes with physical results.
7. Only after those tests, decide whether printed fasteners are adequate for the
   final build or whether the next revision should use metal screws with heat-set
   inserts or another serviceable threaded feature.
