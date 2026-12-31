# LeoCAD MCP stdio trial

Use a [Python-enabled build](python-dependencies.md) and start the executable
directly from a dedicated writable workspace. For example, configure a local
MCP client to run this command with the workspace as its working directory.

```sh
cd /path/to/workspace
/path/to/leocad --mcp
```

LeoCAD uses its usual parts library. On macOS use the executable inside
`LeoCAD.app/Contents/MacOS/LeoCAD`. No LeoCAD window opens. Qt still needs a
working OpenGL context, which may require a desktop session or a virtual display.

The trial uses [MCP 2025-11-25](https://modelcontextprotocol.io/specification/2025-11-25/basic/lifecycle).
Send one UTF-8 JSON-RPC message per line (up to 1 MiB), starting with
`initialize` and `notifications/initialized`. Use `tools/list` for the input
schemas. Requests run serially. Keep stderr separate for diagnostics. Close
stdin to stop the server. LeoCAD also accepts a `shutdown` request followed by
`notifications/exit` for clients that keep stdin open. The server has no
access to a running LeoCAD session.

## Generated tools

The server generates tool names, descriptions and input schemas from the same
binding metadata as the [Python reference](python-api.md). Only selected
operations are available. Class members use `Class_member` names. The batch
method `Model.add_pieces` is exposed as `add_pieces`. Read or write individual
fields through the per-class property tools.

Tool schemas describe each overload as an `anyOf` alternative. Use the Python
parameter names, JSON arrays for tuples, and the listed string values for enums.
A nullable parameter accepts JSON `null`. References are strings with the
expected type prefix. The server resolves them before calling Python, including
inside arrays and placement dictionaries.

## Finding and measuring parts

`search_parts` ranks exact IDs and normalized descriptions first, then
description prefixes, reordered prefixes, whole words and substring matches.
Both `brick 2x4` and `brick 2 x 4` find the standard brick. Exclusions and
ranking apply before pagination.

Use `get_part` with either `part_id` for one object or `part_ids` for up to
100 objects in input order. Each object includes a `ref`. Omit `properties`
for all four fields or choose from `part_id`, `description`, `bounds` and
`connections`. For example, request only the measurements you need.

```json
{"part_ids":["3001.dat","3020.dat"],"properties":["part_id","bounds"]}
```

Bounds include studs and other protrusions. Standard studs are spaced 20
LDraw units apart. A standard brick stacks 24 units high and a plate stacks
8. A brick placed on a deck at Z=0 has its top-center origin at Z=24 and
its stud tips at Z=28. A second brick above it has its origin at Z=48.
The studs fit inside the second brick. Placing it at Z=52 would leave
the two bricks disconnected. Add the height of each new piece to the
supporting surface, so a plate on the second brick goes at Z=56 and
a brick on that plate goes at Z=80.

For two adjacent 2×4 bricks running along X, space their centers 80 units
apart end to end or 40 units apart along Y for side-by-side placement.
Rotate both by 90 degrees around Z and the X and Y distances swap.
Bridge seams in the layer below to hold the assembly together.

For irregular parts, check the actual mounting surfaces. The last row of
each connection frame gives its local position.

## Adding pieces

In Python, `model.add_pieces(pieces)` accepts an iterable of dictionaries with
the arguments of `PieceCollection.add`. It opens its own edit, so call it outside
`model.edit()`. It returns a tuple of new piece handles in input order. Failure
rolls back the entire batch. Placement errors identify the zero-based index
and part ID when available, followed by the original error detail.

For MCP, pass up to 1,000 placements per call. Each batch appends to the
specified model or to the background file's main model by default. Positions
use LDraw units with Z up, rotations use XYZ degrees and colors use LDraw
codes. After initialization, send this line.

```json
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"add_pieces","arguments":{"pieces":[{"part_id":"3001.dat","color":4,"position":[0,0,24]}]}}}
```

Text results contain JSON. The result includes the target `model` reference,
the new `pieces` with their `ref` values, the total `piece_count` and the
completed model's `parts_list`. For large batches, pass `"compact": true` alongside
`pieces` to return only `model`, `added_count` for this batch and `piece_count`
for the entire target model. This skips inventory generation and registration
of individual piece references. The Python return value is unchanged.

References are opaque strings valid only in the current process. Reading the
same object or collection again returns the same reference. Identical placements
have distinct references. For example, use the first piece's `ref` in place of
`<piece-ref>`.

```json
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"Piece_get_properties","arguments":{"piece":"<piece-ref>","properties":["position"]}}}
```

- `File_get_properties` returns the main model reference in `main_model.ref`.
  Pass it as `model` to
  `add_pieces`, `Model_get_parts_list`, `Model_get_properties` or `Model_save_image`,
  or omit it to use the main model.
- To create a submodel, pass `models.ref` from `File_get_properties` as `collection`
  to `ModelCollection_add` with a `name`. Use the returned model reference as
  `model` to add its parts, then as `part_id` in a parent placement.
- `Model_get_properties` returns a reference and count for `pieces`. Pass `pieces.ref`
  as `collection` and a piece reference as `piece` to `PieceCollection_remove`.
  Removal invalidates that piece reference.
- Read or write `transform` with `Piece_get_properties` or `Piece_set_properties`.
  It is a 4×4 matrix with translation in the last row.
- `Model_set_selection` accepts an `objects` array of piece, camera or light
  references and optional `focus`.

## Reading and writing properties

Use `Piece_get_properties`, `Model_get_properties`, `Camera_get_properties`,
`Light_get_properties` or `File_get_properties`. The `properties` argument in
`tools/list` lists names, Python types and docstrings. Omit it to read all
properties. The file is the current session file and the model defaults to
its main model. Other tools take a `piece`, `camera` or `light` reference.

```json
{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"Piece_get_properties","arguments":{"piece":"<piece-ref>","properties":["color","position"]}}}
{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"Piece_set_properties","arguments":{"piece":"<piece-ref>","color":4,"position":[0,0,24]}}}
```

Each class except `File` has a matching `_set_properties` tool. Pass one or
more writable fields directly. The tool applies the update as a unit and returns
the updated values. If a setter fails, the previous values are preserved.
Send `step_show` and `step_hide` together in either order to move a visibility
range. Use `null` for an open end. Supply either a full `transform` or its
components, and choose one of `rotation` and `rotation_matrix`.

To apply the same fields to several objects, replace `piece`, `camera` or
`light` with `pieces`, `cameras` or `lights` on the corresponding setter.

```json
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"Piece_set_properties","arguments":{"pieces":["<first-ref>","<second-ref>"],"color":4}}}
```

To set different values, pass a list of objects. Each entry takes its own
`piece`, `camera` or `light` reference and at least one writable field.
Keep all property values inside the entries when using this form.

```json
{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"Piece_set_properties","arguments":{"pieces":[{"piece":"<first-ref>","position":[0,0,24]},{"piece":"<second-ref>","color":4}]}}}
```

For either batch form, supply 1–1,000 distinct references from one model. The result is an array
in input order with each object's `ref` and updated fields. The entire batch
rolls back on failure. Only one object can receive `focused: true`.

For `Model_set_properties`, pass `selection`
as an array of object references. Reading a selection or collection returns
only its `ref` and `count`.

Use `lights.ref` from `Model_get_properties` as `collection` in `LightCollection_add` with
a `type` such as `point` and a `position` to create a light.

## Reading several objects

Each getter except `File_get_properties` accepts one reference, a list of
1–1,000 references of the same type, or a matching collection reference.
Choose one form per call. One reference returns a single object containing
the requested fields. A list returns an array in input order, including
repeated references. Both list and collection reads include each object's
`ref`. Pass `properties: []` for references alone or omit `properties` for all fields.

| Getter | List argument | Source for `collection` |
| --- | --- | --- |
| `Piece_get_properties` | `pieces` | `pieces.ref` from `Model_get_properties` |
| `Camera_get_properties` | `cameras` | `cameras.ref` from `Model_get_properties` |
| `Light_get_properties` | `lights` | `lights.ref` from `Model_get_properties` |
| `Model_get_properties` | `models` | `models.ref` from `File_get_properties` |

For example, after a compact batch, request `{"properties":["pieces"]}` from
`Model_get_properties`. Use `pieces.ref` to retrieve a page of pieces, then
read positions for two of the returned references.

```json
{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"Piece_get_properties","arguments":{"collection":"<collection-ref>","properties":["part_id","color"],"offset":0,"limit":100}}}
{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"Piece_get_properties","arguments":{"pieces":["<first-ref>","<second-ref>"],"properties":["position"]}}}
```

For mixed selections, pass the selection's `ref` as `selection` to
`Selection_get_objects`. Pieces include `ref`, `part_id` and `color`.
Cameras and lights include `ref` and `name`.

Only collection and selection reads support pagination. They return the total
`count` and an `items` array in order. The zero-based `offset` defaults to 0.
The `limit` defaults to 100 and accepts 0–1,000. A zero limit or an offset past
the end returns an empty page. Pages reflect the current collection, so edits
can shift indices between calls.

Use `ModelCollection_duplicate` with `collection`, `model` and a new `name` to
copy a model. Use `ModelCollection_remove`, `PieceCollection_remove`,
`CameraCollection_remove` or `LightCollection_remove` with the collection and
item references to remove one item. Removing a model also invalidates references
to its collections and objects. `PieceCollection_clear`, `CameraCollection_clear`
and `LightCollection_clear` invalidate all items while keeping the collection
reference usable.

## Rendering and saving

For a fitted view without adding a camera, pass `viewpoint` to
`Model_save_image` or supply both `latitude` and `longitude` in degrees
from -360 to 360. Choose one of these options or an existing `camera`.
The Python equivalent accepts a `Camera.Viewpoint` enum member.

```json
{"viewpoint":"top","width":800,"height":600,"path":"deck.png"}
{"latitude":30,"longitude":45,"width":800,"height":600}
```

Both image tools return an inline PNG. The optional `path` also saves that
image to a bare `.png` filename in the workspace. Existing files are protected
by default. Pass `"overwrite": true` to replace a regular file after rendering
succeeds. Directories and symlinks are always rejected.

Pass `cameras.ref` from `Model_get_properties` as `collection` to `CameraCollection_add`.
Supply `position`, `target` and optionally `projection` (`perspective` or
`orthographic`). Pass the returned `ref` as `camera` in subsequent calls.

1. Call `Camera_set_viewpoint` with `viewpoint` such as `front`, a `position`
   alone, or `position`, `target` and `up` together.
2. Call `Camera_frame` with the desired `width` and `height`. Read the fitted
   `position` with `Camera_get_properties`.
3. Call `Model_save_image` with the same dimensions and camera. The camera
   must belong to the target model. Omit it to use a fitted home view.
   Pass `step` to render one construction step without changing `current_step`.
   The default is the current step.

- `search_parts`, `get_part` and `get_colors` return library data. Searches
  default to 50 results and accept up to 200 per call.
- `PartInfo_save_image` takes either a `part_id` or the `ref` from `get_part`
  as `part_info`, plus optional `orientation` and `color`.
  Both image tools return a single PNG as image content. Each dimension
  defaults to 512 pixels and accepts 1–2048.

## Working with files

The session starts with an untitled background file. Use a single `.ldr` or
`.mpd` filename in the launch directory, such as `{"path":"trial.mpd"}`.
File tools reject symlinks. The workspace restriction applies only to explicit
file operations. Open trusted models only, since LeoCAD can load referenced
models and textures from outside the workspace.

- `File_save_as` creates a new file and adopts its path. Existing names are
  rejected. `File_save` overwrites the current file at its existing path.
  Both preserve references.
- `File_new` starts fresh. `File_open` loads an existing file by `path`.
  Both return `main_model.ref` and discard unsaved changes on success.
  References to the previous document's contents expire. Library part
  references remain valid. A failed open leaves the current document intact.

Save before replacing the document or closing stdin to keep your work.

Run the pipe test from the repository root with
`python3 tests/python_mcp.py /path/to/leocad library.bin`. Set
`LEOCAD_BINDINGS_TEST` to the binding test executable to compare tool
descriptions with the Python exporter during the test.
