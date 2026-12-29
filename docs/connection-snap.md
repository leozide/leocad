# Connection snapping

This guide follows connection data from the shadow parts library into placement.
The current placement solver is `lcPlacementSolver` in
[`common/lc_placement.cpp`](../common/lc_placement.cpp).

## Loading connection definitions

When the library builds a part mesh, it also builds that part's connection
list. The library prefers `shadow.bin` beside the parts library and falls back
to the embedded `resources/connections.zip` for stud and receiver definitions.
The embedded file only has some of the studs and receivers, and no hinges, balls or
clips. Without `shadow.bin`, `HasConnectionLibrary()` is false: LeoCAD writes a
message to standard error when it starts, the About dialog says so, and
`check_model` has a warning. To make the file, run `prepare_libraries.py` in
`tools/setup`, or copy it from a LeoCAD package, and put it into the folder of
`library.bin`.

The library indexes normalized, upper-case paths and extracts entries up to 1 MiB.
While indexing the ZIP, the library combines each indexed path and its stored
CRC-32 into a cache checksum. The connection cache key uses this checksum and
the indexed entry count. Changes to the ZIP timestamp or archive size alone
leave the cache valid. If a cached connector fails validation, the library rebuilds
the mesh and connections from source.

[`lcConnectionLoader::Load()`](../common/lc_connectionloader.cpp) reads the
part's LDraw geometry while tracking type-1 subpart references and active
texture branches. It collects `0 !LDCAD SNAP_*` directives from the shadow
library files corresponding to the geometry. Definitions can be declared in a
part, inherited through referenced subparts, or brought in through `SNAP_INCL`.
Included definitions are transformed by their include frame and scale; an
optional grid expands them into repeated connection points. `SNAP_CLEAR` can
remove prior definitions by id or clear the current set. Nested `SNAP_INCL`
directives are processed depth first using an explicit stack. The loader
skips paths already active in the current chain and has no fixed depth limit.
`SNAP_CLEAR` in an included file only affects that file's records.
Includes read only shadow directives, so they do not copy connections
inherited through the included part's geometry. Cycle checks use
resolved archive paths, so `pin.dat` and `p/pin.dat` identify the same file
when the primitive exists. Malformed or invalid transforms are discarded.

Each part can have up to 131,072 connection records before terminal stud
extraction. A separate 128 MiB budget estimates cumulative expansion costs
across grids, includes, referenced geometry and the final list. Each include
costs 4 KiB plus the uncompressed file size even if it produces no records.
Clearing records does not reset this budget. If the loader exceeds
it, the part keeps its mesh and loads without connections.

The loader supports cylinder, clip, fingers, and generic definitions. It
converts the loaded frames and dimensions from LDraw coordinates to LeoCAD
coordinates and derives standard stud/receiver types for eligible cylinders.
The resulting connection vector is stored with the piece data and serialized
with built-piece cache data.

## Runtime connection data

[`lcConnection`](../common/lc_connection.h) is the common runtime record. Its
`Frame` maps connector-local coordinates into the piece's local LeoCAD frame;
its local connector axis is +Z. `Scale` applies along the connector's local
axes, `Group` restricts which connection groups can mate, and `Shape` holds one
of four shape-specific records. Loader-only ids and transform policies are
used while processing directives and are not retained in the runtime record.

- **Cylinder** stores an ordered axial profile of sections (round, axle,
  square, or flex markers), each with radius and length. Gender, end caps,
  centered/sliding flags, and a derived standard stud type further describe
  the connection.
- **Clip** stores its radius, length, centered flag, and whether it can slide.
- **Fingers** stores the widths of the alternating fingers, radius, centering,
  and the first finger's gender.
- **Generic** stores a point/box/cube/cylinder/sphere bound, dimensions, gender,
  a match rule (`group`, `shape`, or `size`), and optional placement behavior.

`GetMatings()` compares two records, first requiring equal groups, then
dispatching to the corresponding shape matcher. A mating is more than a yes/no
result: `lcConnectionMating` carries the axial offsets for both connectors,
relative direction, allowed sliding travel and which side slides, plus details
used to rank axle fits and constrain clip-on-bar placement. Cylinder matching
checks section profiles and dimensions, caps, and sliding behavior; fingers
match complementary alternating widths; generic shapes use their match rules.
`IsCompatibleWith()` is the boolean convenience wrapper around this calculation.

## Placement and snapping

`lcPlacementSolver` is called from the insertion/drag placement path after a
proposed transform has been calculated. It first refreshes connection
placement state when the model, current step, history head, inserted part, or
source connection revisions changed. Stationary endpoints are built from
visible, unselected pieces; moving endpoints come from the inserted piece or
the selected drag set. A world-X sort and each endpoint's axial reach limit
avoid comparing every pair. Endpoints retain the source connection, its world
origin and normalized +Z direction, a transverse reference direction, reach,
and standard stud type when present.

### Ordinary pair snapping

`FindSnap()` tests candidate moving endpoints against nearby stationary ones.
For a pair, `GetSnapCorrection()` does the geometric work:

1. It rejects distant endpoints. New stud-to-stud candidates must have
   opposite standard stud types and aligned directions. Other candidate types
   can be searched across the sum of both connectors' axial reaches.
2. It asks `GetMatings()` for all valid profile fits. For ordinary stud pairs,
   the correction translates the stud center onto the receiver center. Other
   fits place the mating offsets together, orient the moving axis along the
   mating direction, and use the transverse axes to align keyed profiles or
   generic connectors. Generic `free` and `retain` placement modes preserve
   the current orientation.
3. It clamps the requested seat position to any declared sliding travel. Each
   fit is scored by the remaining anchor distance, axis alignment, transverse
   rotation, and a small penalty for axle-in-round-hole fits, so an equally
   close pin fit wins. The lowest-scoring fit becomes a rigid transform.

The geometry and the occupancy checks are in `lcConnectionSeating`
([`common/lc_connectionplacement.cpp`](../common/lc_connectionplacement.cpp)),
which knows nothing about views, so that code without a mouse can also use them.

The geometric fit is only a candidate. The projected seat and moving anchors
must also be close on screen (normally within 12 logical pixels) and have valid
depth. A ray hit on the hovered surface helps disambiguate depth; without that
hit, the view direction is used. A hovered studded face has a wider world-space
allowance so the gaps between studs remain selectable. The final anchor
correction is limited to 20 model units.

Before accepting the candidate, the solver checks occupancy. A stud,
a hinge, a clip or a ball that is already engaged is exclusive. Shafts and holes
record the axial span that is occupied, so a pin can hold two beams, and allow a
new engagement only when its span does not overlap. The solver then applies the candidate transform virtually to
all moving endpoints and checks their contacts against the stationary set; a
candidate is discarded if it would create an exclusive or overlapping
engagement elsewhere in the moving assembly.

Among surviving pairs, `FindSnap()` chooses the smallest screen-space distance.
It first rechecks the currently retained pair. The default release radius is
16 pixels; it can grow to cover the initial move into a farther seat. A 3-pixel
switch margin keeps a current pair from being replaced by a barely closer
neighbor. `ScreenCorrection`, the retained endpoint pair, and the snapped
transform are carried across pointer updates. Connection revisions or a change
to the model's placement context rebuild the target set and keep the old target
only if its endpoints are still valid.

### Ray-directed bore and clip snapping

When a placement ray is available, `FindBoreSnap()` can target open ends of
female bores with male inserts, including single-ended blind bores. With a
placement ray, new pin and axle snaps must pass this opening test. It projects
an open mouth, tests whether the cursor ray directly intersects it (or is
within the screen tolerance), then aims the insert at the bore. The ray test
uses the opening profile, including square receivers, and capped ends are not
considered openings. A uniform uncapped shaft aims at the center of a
through-bore. At a blind bore, it aims at the mouth and the mating offsets seat
its tip. The 20-unit limit applies to lateral correction in that case. Other
inserts aim at the mouth with the usual correction limit. All candidates still
have to pass the mating and occupancy checks.

`FindClipSnap()` handles clips and round bars in either moving/target
orientation. It picks the visible clip volume or round section of a bar,
chooses an axial seat along the bar when applicable, and passes that picked
position into mating so a clip cannot snap to a different point along it. Ray
candidates prefer a direct intersection over a screen-space estimate, then the
nearest depth, then the smaller required correction. Existing clip snaps get
priority to reduce target flicker. Clip/bar contacts also undergo a visibility
check against the ray. In a ray-only context, the solver stops after these
specialized searches; in other contexts it combines their result with ordinary
pair snapping according to the surface hit and retained snap state.

### Stud turns

If the user is placing against a studded face with turn context, ordinary stud
anchors can seed a turn search. The solver keeps at most eight nearby anchor
candidates, looks for a matching second stud at the same radial distance, and
derives a rotation around the first target stud. Turns are limited to 45
degrees, and the projected grab point must remain within 24 pixels of the
cursor. A turned placement must produce at least two valid stud contacts; the
solver prefers more contacts, then a closer grab point, then a smaller angle.
If an unturned correction covers as many contacts, it keeps the original
rotation. The turned snap is retained around the projected grab point so it
releases naturally as the cursor moves away.

The chosen correction is combined with the proposed transform and returned as
a connection placement result. If the candidate searches find no transform
that passes fit, reach, screen/depth, and occupancy checks, the caller keeps
the ordinary surface or free placement result.

### New hinges and balls

A new piece hangs at the mouse by its origin, so its half of a hinge is far from the other
one. If nothing else connects the piece, `GetJointPlacement()` looks for a hinge or
ball under the mouse that isn't hidden, and `FindSeats()` finds the place for it, as for the MCP
tool `attach`. Any other connection of the piece is more important, so this never changes where studs,
pins, axles and clips snap to.

## Placement without a mouse

`lcConnectionPlacement`, in the same file as `lcConnectionSeating`, finds the places
where a piece can be connected to another one. The MCP tools `list_connectors` and
`attach` use it. `GetConnectors()` lists the connections of a piece and the ones that
they are connected to. `FindSeats()` puts each connector of the piece on each one of the
target that is compatible, in all directions that are possible, and leaves out the places
that `CanSeat()` rejects. It sorts the others, and uses the rules of the model check
to find the first ones without overlaps.
