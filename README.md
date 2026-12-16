# Fission540

Open-source, Linux-only parametric CAD with a Fusion 360-style workflow: sketches, a feature timeline, components and joints, drawings, rendering and FEA. No cloud features.

Status: early (Phases 1-2 in progress): sketches with constraints and dimensions, extrude, save/open. See [docs/PLAN.md](docs/PLAN.md) for the architecture and roadmap.

## Stack

- C++20, CMake, Qt6
- OpenCascade (OCCT) geometry kernel, accessed only through `src/kernel`
- Catch2 tests

## Build

```sh
./scripts/setup-ubuntu.sh        # Ubuntu 24.04: installs build dependencies (sudo)
./scripts/setup-arch.sh          # or Arch Linux / Omarchy (sudo; update the system first)
cmake --preset release
cmake --build --preset release
ctest --preset release
./build/release/app/fission540
```

On Wayland the app runs through XWayland (`QT_QPA_PLATFORM=xcb` is set automatically) because the OCCT viewer uses a native X11 window.

## Modelling

- **Create Sketch**, then click an origin plane or a flat face of the model. Draw with Line (L), Rectangle (R), Circle (C), Arc (A, three points) and Point; clicks snap to existing points and curves and add the matching constraints, and nearly horizontal or vertical lines snap and are constrained. After the first click, type values instead of dragging: rectangle width, Tab, height; line length, Tab, angle; circle diameter; Enter places the shape, and each typed value becomes a dimension. Esc or right-click ends a tool.
- More sketch tools, as in Fusion: Center Rectangle, Polygon (type the diameter; Tab for the number of sides), Slot (two centres, then the width), Mirror (pick curves, then the mirror line; a construction line is taken straight away) and sketch Fillet (click a corner, type the radius). Fillets keep a construction "virtual sharp" at the corner, so dimensions to the corner keep working.
- **Center Point Arc** (centre, start, end), **Tangent Arc** (from the end of a line or arc, tangent to it, chaining on) and **3-Point Rectangle** (two corners along one side, then the width; kept square with parallel / perpendicular constraints), grouped under Arc and Rectangle in the ribbon.
- **Spline**: click the points it passes through; Enter or double-click finishes, clicking the first point closes it. Its ends take constraints like any curve's; drag the fit points to reshape it. **Offset** (O): click a curve and its connected chain of lines and arcs (or a circle) is copied to the side of the cursor; corners are re-joined, and one dimension drives the whole offset.
- Trim (T) removes the piece of a curve between its nearest intersections; Extend grows a line or arc end to the next curve; Project (P, the CREATE row's Project / Include button) brings model edges and faces, or other sketches' curves, into the sketch as fixed (purple) geometry that can be constrained to and closes profiles.
- In the Select tool, click or Shift-click geometry and apply constraints from the sketch toolbar; drag points, lines and circles; Delete removes; X toggles construction. Sketch Dimension (D) works as in Fusion: click a line, circle or arc, or two items (points, lines, circle centres), move the cursor to place the dimension (beside or above a slanted pair gives vertical or horizontal instead of aligned), click, then type the value and press Enter. If the sketch already fixes that size, it becomes a driven dimension, shown in brackets. Double-click a dimension to retype it. Blue geometry can still move, black is fully constrained.
- The interface follows Fusion's: a light ribbon with SOLID and SKETCH tabs, icon buttons in CREATE / MODIFY / CONSTRAINTS groups whose titles open the full menus, a browser with visibility checkboxes, and a timeline of feature icons with roll-back controls along the bottom. While sketching, the SKETCH tab replaces SOLID; right-click for the marking menu. **FINISH SKETCH** (the green button, or Ctrl+Enter), then **Extrude** (E): click profiles to add or remove them, set distance, direction and operation, and watch the preview.
- **Revolve** turns profiles around a line of their sketch (click it in the view, or pick it or an origin axis in the dialog) by any angle, joining, cutting, intersecting or making a new body.
- **Extrude** options as in Fusion: the extent can be a distance, **To object** (click a flat face or construction plane parallel to the sketch) or **All** (through everything, the way the distance's sign points); a **taper angle** drafts the sides (negative narrows; corners stay sharp); **Thin extrude** makes walls of a set thickness inside, outside or centred on the profile's edges.
- **Change Parameters** (MODIFY): named user parameters with expressions (`width / 2 + 1 in`, units mm/cm/m/in/ft/deg/rad, `sqrt`, `min`, `max`, trig in degrees). Type a parameter name or expression into a sketch dimension's value box and the dimension follows the parameter (shown as `fx:`); changing a parameter updates every sketch that uses it. Feature dialogs' number fields take expressions and parameter names too (evaluated when entered).
- **Measure** (I, INSPECT): click an edge or face for its length or area, and a second one for the minimum distance between them (drawn in the view, with X/Y/Z components) and the angle between flat faces or straight edges.
- **Section Analysis** (INSPECT): click an origin or construction plane or a flat face (and set an offset) to cut the view of the bodies open there, with hatched caps; click it again to remove the section.
- **Navigation bar** (bottom right, as Fusion's): Orbit, Pan and Zoom tools for left-drag navigation (Esc stops), **Look At** (click a face to view it square on), Fit, Home, and **Display Settings**: visual style (shaded with visible edges, shaded, wireframe) and perspective / orthographic camera.
- **Undo / Redo** (Ctrl+Z / Ctrl+Y) step through the design: every finished feature, sketch, delete, suppress or timeline move is one step. Inside a sketch they undo sketch edits.
- **Sweep** carries a profile along a path: click the profile, then any curve of the path (the chain of lines, arcs and splines joined to it is used). **Loft** makes a solid through two or more profiles clicked in order (sketch them on offset planes), smooth or ruled.
- **Fillet** (F) and **Chamfer** round or bevel edges: click edges, or a face to take all its edges, and set the radius or distance; the preview updates as you go. **Shell** hollows the body, opening the faces you click (none gives a closed hollow).
- **Pipe** sweeps a round section (solid or hollow, with a wall thickness) along a chain of sketch curves; **Coil** winds a spring around a sketch circle: revolutions, height and wire size.
- **Hole** (H) drills a hole at the points of a sketch (all of them, or click points to turn their holes off and on): simple, counterbore or countersink, to a depth (with a 118° drill point) or through all. **Rectangular / Circular Pattern** repeats an Extrude, Revolve or Hole along one or two axes or around one.
- **Press Pull** (Q) moves faces along their normals; type a distance, negative to push in. A flat outside face keeps the rounds along its edges (the rest of the body stretches under them); other faces, such as a hole's wall, are offset with their neighbours following.
- **Move/Copy** (M) moves and turns bodies (X/Y/Z distances, then an angle about an axis through the bodies' middle), or leaves the originals for a copy. **Mirror** reflects bodies across an origin plane, construction plane or flat face, joined to the original or as a new body. With one body it is picked for you.
- **Draft** tilts faces for moulding: click the pull plane (a flat face or origin plane), then the faces, and set the angle.
- **Appearance** (Shift+A): pick a material (satin aluminium, steel, brass, copper, gold, coloured plastics, rubber, oak) and click bodies to show them in it; metals get bright tinted highlights. Appearances are saved with the design and undoable, but are not timeline features.
- **Combine** joins, cuts or intersects a target body with tool bodies (optionally keeping the tools); **Split Body** cuts bodies in two along an origin or construction plane or a flat face; **Scale** resizes bodies about their middle or the origin.
- **Offset Plane** (CONSTRUCT) makes a plane parallel to an origin plane, another construction plane or a flat face; sketches placed on it follow it when its distance changes. Construction planes are listed in the browser and can be hidden.
- Double-click a timeline entry (or a sketch in the browser) to edit it; right-click for roll back, suppress and delete. File > Save writes a `.f540` design ([format](docs/formats/f540.md)).
- Right-click the viewport for Fusion's marking menu: Repeat and common commands in a ring around the cursor (click one, or click in its direction), more in the list below; in a sketch it leads with Finish Sketch and offers constraints for the selection, and during Extrude it offers OK / Cancel.
- Navigation as in Fusion: middle-drag pans, right-drag or Shift+middle-drag orbits around the point under the cursor (a right click without dragging opens the marking menu), double-clicking the wheel fits the view, the wheel zooms; View > Home (Shift+F6) returns to the isometric view.

## Opening Fusion 360 files

File > Import reads `.f3d` geometry directly (bodies, all faces/edges). Components are placed; sketches and the timeline are not decoded yet. See [docs/formats/f3d.md](docs/formats/f3d.md).

Command-line check / conversion:

```sh
./build/release/src/io/fission-f3d2step design.f3d out.step
FISSION_F3D_SAMPLES=~/f3d-samples ctest --preset release -R f3d   # import a folder of your designs
```

## Moving designs out of Fusion 360

`tools/fusion-bridge/` is a Fusion add-in that works both ways: it exports designs (one, or a whole project) to `.f540x` bundles — parameters, sketches, timeline, components, joints, plus STEP and the original `.f3d` — and rebuilds a bundle back in Fusion as a parametric design. See its [README](tools/fusion-bridge/README.md).

## Layout

```
src/kernel    B-rep interface + OCCT implementation
src/core      Document, features, timeline
src/features  Concrete modelling features
src/io        File import/export (Fusion .f3d reader, STEP)
src/viewer    OCCT 3D viewport widget
src/ui        Main window, browser, timeline
app/          Executable entry point
tests/        Catch2 tests
tools/fusion-bridge  Fusion 360 add-in: .f540x export and import
tools/f3d     .f3d format research scripts
```

## Licence

GPL-3.0-or-later. See [LICENSE](LICENSE).
