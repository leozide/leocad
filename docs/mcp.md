# Using LeoCAD from an AI assistant (MCP)

LeoCAD has a built-in server for the [Model Context Protocol](https://modelcontextprotocol.io)
(MCP). A program that supports MCP, such as Claude Code, can use it to search
the parts library, build and change the model that is open in the LeoCAD window,
look at pictures of it, and open, save and export files. You see every change
as it happens, and can undo it or keep working on the model yourself.

The server is off by default and only accepts connections from the same
computer. Read [Security](#security) before you turn it on.

## Connect a client

There are two ways to connect, both have the same tools.

### HTTP: connect to a window that is already open

Turn the server on in one of these ways:

- **Preferences > General > MCP Server > Enable MCP server.** This starts the
  server right away and every time LeoCAD starts, until you turn it off again.
- Start LeoCAD with `leocad --mcp-http`, which only turns it on for this run.

The status bar shows `MCP :3845` while the server is on. Its address is
`http://127.0.0.1:3845/mcp`. To add it to Claude Code:

```sh
claude mcp add --transport http leocad http://127.0.0.1:3845/mcp
```

If you set a [token](#security):

```sh
claude mcp add --transport http leocad http://127.0.0.1:3845/mcp --header "Authorization: Bearer YOUR_TOKEN"
```

Other clients need the same address, and the "Streamable HTTP" transport if they
ask for one.

### stdio: let the client start LeoCAD

```sh
claude mcp add leocad -- /path/to/leocad --mcp-stdio
```

Many clients are configured with a JSON file instead:

```json
{
  "mcpServers": {
    "leocad": {
      "command": "/path/to/leocad",
      "args": ["--mcp-stdio"]
    }
  }
}
```

The executable is `LeoCAD.app/Contents/MacOS/LeoCAD` on macOS and `LeoCAD.exe` in
the installation folder on Windows.

What happens when the client starts LeoCAD depends on the port, which is 3845
unless you change it:

- **A LeoCAD that you started already has the port**, because its server is on or
  because another client started it. The new process opens no window and doesn't
  need a display, it only forwards the messages to the LeoCAD that is running. If
  that one is closed, the client gets an error for each request. A model file on the
  command line is ignored, the project that is already open stays open.
- **That LeoCAD doesn't answer**, for example because it's drawing a large model. The
  new process waits up to 25 seconds. After that the client gets an error for each
  request, instead of a second window with another project.
- **Nothing uses the port.** The new process opens a LeoCAD window and works with
  that one. It also turns on the HTTP server for this run, protected by a
  [token](#security), so that the next client uses the same window. This requires a
  display.
- **Another program or another user has the port.** LeoCAD opens a window that only the client
  that started it can use, and writes a note to standard error.

### Options

| Option | Meaning |
|---|---|
| `--mcp-http` | Turn on the HTTP server for this run. |
| `--mcp-stdio` | Use standard input and output, as described above. |
| `--mcp-port <port>` | Use another port from 1024 to 65535 for this run. |

They can't be combined with the options that export files or images. With
`--mcp-stdio`, standard output only has MCP messages; all errors and warnings go
to standard error, also the ones that are normally shown in a dialog when LeoCAD
starts.

`--mcp` is something else: it starts [another MCP server](python-mcp.md), which has no window and its own tools, and is only in builds of LeoCAD
with Python. It can't be used together with `--mcp-http` or `--mcp-stdio`, and the preference and `--mcp-port` do nothing with it. Other builds
refuse `--mcp` with a message.

If the environment variable `LEOCAD_NO_UPDATE_CHECK` is set, LeoCAD doesn't look for a new version when it starts, whatever the
preferences say. The tests and the scripts in `tools/mcp` use it, so that they never contact another computer. With `--mcp-stdio` LeoCAD never
looks for one.

### Working on LeoCAD itself

A `.mcp.json` file like this one in the root of the repository lets Claude Code start
`build/release/leocad`. This is where the executable is after running `qmake` and
`make` in the root of the repository:

```json
{
  "mcpServers": {
    "leocad": {
      "type": "stdio",
      "command": "build/release/leocad",
      "args": ["--mcp-stdio"]
    }
  }
}
```

If you build in another folder the executable is in `build/release` below that
folder. For example, after `mkdir -p build/qt6 && cd build/qt6 && qmake6 ../..`:

```json
"command": "/path/to/leocad/build/qt6/build/release/leocad"
```

The documentation of Claude Code doesn't say which folder a relative path starts
from. Start it in the root of the repository, or use the full path. A new build only
has a few built-in parts; to use a complete parts library add `"-l"` and the path
of a `library.bin` to `args`, or set the `LEOCAD_LIB` environment variable.

## Tools

| Tool | What it does | Changes |
|---|---|---|
| `search_parts` | Search the parts library by description, file name or category. | |
| `get_part` | Description, size and bounding box of a part or submodel. | |
| `find_sets` | Sets that contain a part, as far as the parts library knows them. | |
| `list_colors` | LDraw colors with their code, name and RGB value. | |
| `get_project` | File name and state of the project, active model and current step. | |
| `list_models` | The models in the project. | |
| `get_model` | The pieces in a model, or a summary of a large one. | |
| `get_ldraw` | A model as LDraw text. | |
| `get_parts_list` | Number of parts needed by part and color, with `custom: true` for parts that are drawn in the project, and with `check` what is wrong with a Wanted List of them. | |
| `list_part_faces` | The faces of a part that a picture can be put on. | |
| `check_model` | Find overlapping and loose parts. | |
| `list_connectors` | Where a piece or part can be connected: studs, holes, hinges, balls. | |
| `get_snapshot` | A PNG picture of a model. | |
| `get_instructions` | The pages of the building instructions: steps, views, new parts and page setup. | |
| `get_instructions_page` | A PNG picture of a page of the building instructions. | |
| `new_project` | Close the project and create an empty one. | project |
| `open_project` | Close the project and open an LDraw or BrickLink Studio file. | project |
| `save_project` | Save the project. | files |
| `export` | Export to Wavefront, COLLADA, CSV, POV-Ray, LDraw or a BrickLink Wanted List. | files |
| `export_instructions` | Save the building instructions as a PDF file or as pictures. | files |
| `set_active_model` | Show another model of the project. LeoCAD keeps the last 10 tabs that this tool and `add_model` opened. | view |
| `add_model` | Add an empty model and show it, can't be undone. | model |
| `put_model` | Create or replace a model from LDraw text, can't be undone. | model |
| `import_models` | Add the models of a file to the project, can't be undone. | model |
| `decorate_part` | Make a part with a picture on one of its faces, can't be undone. | model |
| `edit_model` | Add, move, rotate, mirror, change, remove, group and ungroup pieces. | model |
| `attach` | Connect a new or existing piece to another one, without coordinates. | model |
| `select` | Select pieces to show them to the user. | view |
| `set_step` | Show a building step. | view |
| `insert_step` | Insert a building step. | model |
| `remove_step` | Remove a building step, but not its pieces. | model |
| `suggest_steps` | Sort the pieces of a model into building steps, and with `apply` put them there. | model |
| `edit_instructions` | Change the page setup, the view, page break and visibility of steps, which submodels are callouts, or where the items of a step are. | model |
| `undo` | Undo the last change to a model. | model |
| `redo` | Repeat a change that was undone. | model |

`undo` and `redo` fail and change nothing if they would bring a submodel back that was replaced in between, so that the model would contain itself or have too many levels. The same is true for *Undo* and *Redo* in LeoCAD.

Each call of `edit_model` or `attach` is a single undo step, and changes nothing if one of
its operations fails.

`removed_rotations` in the results of `edit_model`, `insert_step` and `remove_step` is the number of `ROTSTEP` lines that the change removes from the file, with a warning if it isn't 0. The line of a step
follows its pieces if they get another step, see [building-steps.md](building-steps.md#steps-in-files).

### Large models

- `get_model` with `summary` describes a model of any size: the number of pieces by part and
  color, the bounding box in LDraw units, the submodels with the number of times that each one is
  placed, and the number of parts including the ones in submodels. Without `summary` it returns
  the pieces in parts, use `offset` and `limit`.
- `put_model` writes one model per call. `import_models` reads all models of an LDraw file on the
  disk of the computer, which can have up to 2 GB, and leaves the other models of the project as they
  are. It changes nothing if a line is wrong, if a model would contain itself, or if a model already
  exists and `replace` isn't set. The models can be in any order, and can use models that are in the project but not in
  the file. Embedded data (`0 !DATA`) and lines with pictures that aren't in the project are left out,
  a warning names the pictures. The parts are imported without their print, use `open_project` to keep it.
  Lines before the first `0 FILE` that aren't pieces don't belong to a model and aren't imported either, a warning says how many there are.
- `open_project`, `import_models` and `put_model` refuse a file with an error that names the line and the reason, and leave the project as it is, if
  - two models have the same name. Upper and lower case are the same.
  - a model contains itself, also through other ones.
  - the line of a piece doesn't have a color, 12 numbers and a name, or one of them isn't a finite number. Colors are decimal, or direct colors such as `0x2FF8000`; `#FF8000` isn't valid.
  - a piece isn't in a model: after `0 NOFILE`, or before the first `0 FILE` of a file that has one (`open_project` reads the lines there as a model without a name if they come first).
- After `open_project` the main model of the file is the active one, and the text of the result says so. Files that you open yourself still show the models that you had open in them.
- A model with drawn geometry (lines of type 2 to 5, or primitives such as `stud.dat`) is a part that is
  stored in the project. It counts as one part in summaries, and has `inline_part` in `list_models`.
- `get_snapshot` leaves out the lines on the edges of the parts if it fits all pieces in the image and the image has less than 25
  pixels (width x height) for each part, including the ones in submodels. They would cover the colors of parts that small. The preference for
  edge lines is used for all other pictures. Set `edges` to `true` or `false` to choose it yourself, this doesn't change the preferences or the window.
- `get_snapshot` draws models with 50,000 parts or more like the window does: submodels that are so far away that their parts only have a few pixels are
  [simplified](large-models.md#when-a-picture-can-be-different), without studs and lines and with average colors. The text of the result says so if anything in the picture was simplified. Set `detail` to
  `exact` for a picture with all details, which can take a minute for a large model.
- If a picture would take minutes because there is too much to draw, it's [reduced](large-models.md#many-pieces-in-the-same-place), and the text says what is different in this one: that copies in the same place were drawn once, which looks the same, that parts have less details,
  or how many pieces are missing and about how many seconds a picture with all of them takes. The structured result is only there if something was reduced, with `simplified`, `limit_level`, `copies_drawn_once`, `left_out_pieces` and, if pieces are missing and it's possible, `exact_seconds`.
- Comments of other programs, such as `0 !GLOWBRICKS`, stay where they are in the model and can have any length.
- [`tools/mcp/mpd_import.py`](../tools/mcp/README.md) sends a file of any size to LeoCAD, one model after the other.

### Ordering the parts

`export` with the format `pov` also writes the pictures on the parts as `.png` files next to the scene, and lists them in the result. `car.pov` has `car-texture-1.png` and so on, characters other than letters, digits and `-._~` are written
like in web addresses (`a b.pov` has `a%20b-texture-1.png`), so two scenes never share a picture. All files are replaced at the end, or none of them if one can't be written. In the window, *File > Export > POV-Ray* asks before it
replaces pictures. If an earlier export of pictures to this folder was killed, there can be `warnings`, see [instructions.md](instructions.md#files).

`export` with the format `bricklink` writes a Wanted List of the main model and its submodels that can be uploaded to BrickLink, see
[exchange.md](exchange.md#ordering-the-parts-at-bricklink). Its result, and the one of `get_parts_list` with `check`, has a `wanted_list` with:

- `lots`: the number of items in the list, `unconfirmed_ids` of them have the LDraw number because no data says that BrickLink has another one. This is normal for ordinary parts.
- `issues`: the first 100 of `issue_count` problems, each with the `part`, its `color`, the `count` including submodels, and the first 20 ids of the `pieces` in the model
  and of the `submodels` that have the part. `pieces_count` and `submodels_count` are there if there are more.

The `type` says what is wrong. The ones with the `level` `error` are not in the list:

- `missing_part` (error): the parts library doesn't have it.
- `custom_part` (error): it's drawn in the project.
- `no_number` (warning): probably has another number at BrickLink: a print, a sticker, or a part with a number that LDraw made up, such as `u9328`.
- `helper_part` (warning): only a piece of another part, BrickLink may only have the complete one, or an obsolete part.
- `other_brand` (warning): not made by LEGO.
- `no_color` (warning): in the list without a color, because LeoCAD doesn't know its number at BrickLink. Use another color, see `list_colors`.
- `sticker` (info): in the list as the complete sheet of stickers, without a color.

Nothing checks if a part was ever made in its color, so `color_history_checked` is always `false`. No tool connects to BrickLink.

### BrickLink Studio files

`open_project` and `import_models` also read `.io` files, with the same rules for paths. `save_project` and `export` can't write them. The project has no file name after `open_project`, so `save_project` needs a `path`.
BrickLink didn't publish a description of the format, so let the user check the result. See [exchange.md](exchange.md#opening-files-of-bricklink-studio) for what is left out, how the files were tried, and the limits.
Tell the user what these members of the result have:

- `skipped`: the `entries` of the file that were not used (the first 100 of `entry_count`), and the numbers of `textures`, `texture_lines` and `blocks`, such as embedded data.
- `custom_parts`: parts that came with the file and are models of the project now. `replaced_custom_parts` has the ones that the parts library has itself, which are used instead.
- `matched_parts`: parts that were found by their BrickLink number, such as `bl_98138pb174.dat = 98138p2q.dat`. They can be in another place or direction than in Studio.
- `copied_parts`: parts that the parts library doesn't have. The shape comes from the file, without a print, and is a model of the project.
- `renamed`: models and unknown parts that have another name in the project than in the file, as `old = new`, because two names are the same for LeoCAD, or because the name is a path or too long.
- `unknown_parts` and `unknown_colors`: shown as placeholders and in gray. The names are the ones in the file.
- `studio_version`: the version that saved the file, if the file has it.

Names of submodels in Studio have no extension, so `.ldr` is added to them. `import_models` gives the main model the name of the file, and can't add models with names outside of Latin-1, such as Cyrillic ones; `open_project` can.

The first 100 names are listed in each member. Names with folders never get into the project, by the same rule as for `put_model`.

### Finding sets

`find_sets` returns the numbers of sets that contain a part. They come from the notes in the parts library, which about half of its parts have: mostly printed ones,
stickers and rare parts. **It doesn't know the sets of ordinary bricks**, and the numbers are never complete, so `complete` is always `false`, and
a `total` of 0 only means that there are no notes. Up to `limit` sets are listed, 50 by default, beginning after `offset`; `next_offset` is there if there are more. See [exchange.md](exchange.md#finding-sets-with-a-part).

### Decorating parts

`decorate_part` puts a picture on a flat face of a part of the library and makes a new part from it, which is saved in the project. The rules and the limits are in [decorate.md](decorate.md). A client uses it in these steps:

1. `list_part_faces` with a `part` returns `faces`, the largest one first: `id`, `width` and `height`, `center`, `normal`, and `up`, the direction of the top of the picture. The names are the ones of the viewpoints of `get_snapshot`:
   the face `left` can be seen from the viewpoint `left`, which is at +x. `has_curved_faces` says that the part also has curved faces, which can't be used.
2. `decorate_part` with `part`, `face` and the picture: `image_path`, the absolute path of a `.png` or `.jpg` file, or `image_base64` with up to 2 MiB. `fit` is `contain`, `cover` or `stretch`; `scale`, `position` and `rotation` (clockwise) move the
   picture on the face. Transparent pixels show the color of the piece.
3. The result has the name of the new `part`, and an `op` for `edit_model` that adds it, in the `color` of the call. A `position` has to be added. Use the op `set` to change the part of pieces that are there already. This is one undo step.
4. Look at it with `get_snapshot`.

Without a `name` the part gets one that depends on the picture and the other settings, so the same call returns the same part, and `created` is `false`. With `name` and `replace` the part changes in all places where it's used, and its old
picture is removed from the project if nothing else uses it. Only decorated parts can be replaced like this, also ones that were changed with `put_model`.

`decorate_part` with `part` and `remove: true` removes a decorated part and its picture, if no piece uses it. This can't be undone. New parts that no piece uses are not in the file that `save_project` writes. The result and `list_models` say which
ones with `not_saved`, and `removed_parts` has old ones that made room for a new part. See [decorate.md](decorate.md#parts-that-are-not-used).

`get_ldraw` returns the text of a decorated part without its picture. `put_model` accepts this text, also with changes: a line that uses a picture (`!TEXMAP`) is allowed if a picture with this name is in the project already.
Pictures only get into the project with `decorate_part`, which reads and saves them again, or with `open_project`.

`get_parts_list` has the original part as `base_part`, also in the problems that `check` finds.

### Suggesting steps

`suggest_steps` sorts the pieces of one model into building steps, and returns the ids in each step. **It only changes the model with `apply`**, then as one undo step that replaces all steps of
the model. How it works, and what it can't do, is in [building-steps.md](building-steps.md#suggested-steps).

- `max_per_step` is the largest number of pieces in a step, 8 by default. With `use_connections` set to `false` the pieces are only sorted by height.
- `blocked` are pieces that are placed below or into others that are already there; `hanging_count` of them hang on these and have nothing below them, so they are pushed on from below. `floating` are pieces that nothing holds in
  their step. Both list up to 200 ids, the counts include all of them. `before` has the same numbers for the steps that the model had.
- A submodel is one piece of the model. `submodels_without_steps` lists the ones that have more pieces than `max_per_step` in a single step; call the tool for each of them.
- `removed_rotations` is the number of `ROTSTEP` lines that can't stay in the file with these steps, see [building-steps.md](building-steps.md#steps-in-files). There is a warning if it isn't 0.
- `removed_callouts`, `removed_places` (of items that were moved), `removed_views`, `removed_page_breaks`, `removed_hidden_steps` and `removed_lines` (of a later version) count what was set for the old steps in the instructions and
  is removed with them, see [building-steps.md](building-steps.md#instruction-data-in-files). A warning lists them, without `apply` it says what would be removed.
- Up to `limit` steps are listed, 100 by default, beginning with `first_step`. `next_step` is there if there are more. Use the same options for all pages.
- **Limits**: 200,000 pieces in the model, 1 million parts with the ones in submodels, and one minute. Larger models are an error and nothing is changed. Pieces that are removed in a later step or have key frames are an error, too,
  because new steps would change the animation.

### Building instructions

The pages of the building instructions are made from the steps of the models, so a model needs some steps first, see `suggest_steps`. What is on them is described in [instructions.md](instructions.md).

- `get_instructions` lists up to `limit` pages, 50 by default, beginning with `first_page`; `next_page` is there if there are more. Each step has its `model`, its number in the model as `step`, the `number` on the page, its `view` and
  the new `parts`. `own` is `true` if the view was set for this step, and not for an earlier one. `first_step` is there if the pieces of hidden steps before it are included, and `multiplier` if the submodel is needed more than once.
- `get_instructions_page` returns the same picture that is exported, 800 pixels wide by default and up to 2048.
- `edit_instructions` has the ops `page_setup` for the pages of the project, `step` for a step of a model, `callout` for a submodel, and `clear` to remove all that was set for the steps of a model. What is left out in an op stays as it is. A view with
  `latitude`, `longitude`, `roll` and `zoom` is used until the next step with a view of its own, or only for one step with `this_step_only`. **All ops of a call must be for the same model**, and are one undo step of it. `page_setup` belongs
  to the main model.
- The op `callout` with a `submodel` shows its steps in a box next to the step of the model that uses it, and not on pages of its own. It's for all steps that use the submodel, or only for `step`. `"callout": false` takes it back.
  `get_instructions` has the steps of the box in `callouts` of the step, with `multiplier`, how many have to be built. A callout has up to 6 steps and must fit on the page. If it doesn't, the submodel keeps its pages, and `warnings`
  of both tools say why.
- The op `move_item` gives the `picture`, `step_number`, `parts_list` or `callout` of a step another place, `rect` is left, top, width and height as parts of the room for the step: `[0, 0, 1, 1]` is all of it. `get_instructions_page`
  lists where all items of the page are, `get_instructions` only the moved ones. Nothing makes room for an item, so look at the page afterwards; `warnings` say what overlaps. `reset_items` makes one or all of them automatic again.
- `export_instructions` writes a PDF file with 300 dpi or PNG files with 150 dpi, unless `dpi` says something else from 72 to 600. The path `house.png` becomes `house-001.png` and so on. `first_page` and `last_page` export a part.
  The same rules as for `export` are used for the path and for existing files. If anything goes wrong there is no file, and an old one is as it was.
- **Limits**: an export stops after 5 minutes with an error, not counting the time when no page is drawn. Export fewer pages at a time then. LeoCAD can be used meanwhile, see [While a tool is running](#while-a-tool-is-running).
- The Instructions window can stay open, it shows what the tools change and goes to the page, see [instructions.md](instructions.md#working-with-an-ai-assistant). `state` of `get_project` has `instructions_window` while it's open:
  `open`, `minimized` or `exporting`. Only during an export from this window, or while the pages are printed, the tools that change something or write files have to wait. This is also true for `export_instructions`.

### Checking a model

`check_model` looks at all parts of a model, also the ones in submodels, and returns the numbers of mistakes and the first ones of
each type with their id, the submodels that lead to them and their position in the model.

- **Overlaps**: the body of a part is the box around its geometry without the studs on it, so a stud inside of the part above
  isn't a mistake. Two parts overlap if their bodies share more than about 1 LDraw unit in each direction. For
  parts that don't fill their box, such as slopes and arches, the polygons are used instead. Parts that are connected by something else than
  studs, if there is data for that, can be inside of each other near the joint: a hinge that is folded too far is found, but not the pin in its hole.
- **Loose parts**: every part that reaches down to the ground is held, and so is everything that is connected to it. The ground is the
  lowest point of the model. If some parts are deeper than the level that the model stands on, set `ground` to that level.
  Loose parts are returned as groups that hold each other.
- **Not checked**: some parts have no data for their lower side. `hold_not_checked` is the number of parts that only such parts could hold. It's not an error, but
  it's also not known to be right. `hold_not_checked_with_stud` are the ones where the studs are in the
  right place to hold them, the other ones only touch something.
- **The connection library**, `shadow.bin`, has the data for nearly all parts. It's in the packages of LeoCAD, next to the parts library `library.bin`. Without it LeoCAD only knows some of the
  studs, and not the lower side of the plates 1x2, 1x4 and 2x4 (3023, 3710 and 3020) and most other parts. `connection_library` is `false` then, with a warning. If you built LeoCAD
  yourself, or use a library that you downloaded, see [connection-snap.md](connection-snap.md#loading-connection-definitions).
- It doesn't find parts inside of the hollow side of another part or in the space between the polygons of a slope, studs
  that are blocked by a wall, and models that are too weak or can't be put together in any order. Flexible parts and parts that are
  missing from the library are left out.
- **Limits**: a model can have up to 15 million parts, because the check needs about 300 MB of memory for each million. It fails with the
  number of parts if there are more, check the submodels one by one then. LeoCAD can be used during a check, see [While a tool is running](#while-a-tool-is-running), but it needs a lot of memory, so it stops after 5 minutes: `complete`
  is `false` then, there can be more overlaps than the ones that were counted, and nothing is known about loose parts. 10 million parts took 42 seconds.
- If a part overlaps 100 others, the rest of its pairs is left out, because the work for thousands of parts in one place would have no end. `complete`
  is also `false` then, and `crowded_part` is one of these parts. The parts in other places are checked as always.
- It can report parts that are fine: overlaps of clips, bars, hinges and pins that have no connection data and are inside of each other, and
  loose parts that only such a connection holds if both parts have data for their studs. The two halves of some animals, and the heads of a horse and a cow on their body, overlap too.
- Pieces that a later step hides are left out, because they are only there during building.
- The user can see the same problems in the window with [*View > Highlight Problems*](building-aids.md#highlighting-problems).

### Connecting pieces

`attach` puts a piece where its connectors meet the ones of another piece, and computes the position and rotation from the same data that the
mouse uses to snap. `list_connectors` shows the connectors. With these two a client can build hinges, joints and Technic without
any coordinates:

```
attach {"part": "44302a.dat", "color": 0, "to": 16, "type": "click_fingers", "angle": 45}
```

**Connectors** have an index, a type, a position, an axis, and the pieces that are connected there. The types and what they fit in:

- `stud` in `tube`, which is any place that holds a stud
- `pin` in `pin_hole`, `axle` in `axle_hole` and `pin_hole`
- `bar` in `bar_hole`, which hollow studs also have, and in `clip`
- `fingers` with `fingers`, the other half of a hinge, and `click_fingers` with `click_fingers`, a hinge with teeth
- `ball` in `socket`
- `shaft` in `hole`: other round shapes, such as large turntables

How the tools use them:

- `list_connectors` takes `piece`, with positions in the model and `connected_to`, or `part` for one that isn't in a model, with positions relative
  to its origin. The index of a connector is the same in both. It returns 100 connectors, use `offset`, `limit`, `type` and `free_only` for parts with more.
  A submodel has the connectors of all its parts. `free` is `false` if there is no room for another piece; a long bar can
  have several clips and is free until it's full. Studs that are connected inside of a submodel are never free.
- `attach` takes `part` and `color` for a new piece or `piece` to move one that is already there, and `to`. A moved piece leaves its group behind.
- A moved piece also leaves the pieces behind that are connected to it. The result lists the ones that lost their connection as `disconnected`, with the index of one of their connectors, and
  there is a warning. With `with_connected` everything that hangs on the piece moves with it, as if it were a single piece: all pieces that are connected to it and don't lead to the target in
  another way. `moved` has the ids of all pieces that moved. They must not overlap anything at the new place either.
- `connector` (of the piece) and `to_connector` (of the target) are an index or a point `[x, y, z]`, which uses the connectors next to it. On a bar or an axle the
  point also chooses the place along it. `type` only uses pairs where one connector has this type, for example the hinge instead of the studs. Leave them
  out to use the best place.
- **The best place is used** if there are several: next to the points, then on top of the target with the studs up, with the lowest studs of a submodel, then with the most connections, then
  turned as little as possible. A new piece starts with the direction of the target. It only goes below the target if there is no room on top. `alternatives` has up to five others. To use one of
  them, undo and repeat the call with its number as `seat`. All numbers below `seat_count` work, which are at most 1,000 places. `dry_run` only returns the places.
- **It never overlaps**: places where the piece would be inside of others by the rules of `check_model`, or needs a connector that is taken, are left out. If
  nothing is left it fails, says which pieces are in the way, and changes nothing. With `allow_overlap` it uses the best of these places and warns.
- **Two pieces that are connected by a hinge, a clip, a pin or a ball** can be inside of each other near the joint, but not further away. So a hinge that is turned into its other half is refused,
  and if there is an `angle` the error says which one is next to it that works.
- `angle` turns the piece around the axis of the target's connector. An axle in an axle hole only fits every 90 degrees, and fails with other angles. It starts at the current direction of
  the piece, or at the direction of the target for a new one. That's not the direction that is used without `angle`, which is the best one: the two halves of a hinge or a ball joint are folded if
  they have the same direction, so an angle of 0 is often refused.
- **A ball** can be turned in any direction, but `angle` only turns it around the axis that `list_connectors` shows, which is vertical for most plates with a ball, and never puts the piece upside down. Use `rotation` for the others: the
  exact rotation of the piece in the model, a matrix of 9 numbers like in `edit_model`. LeoCAD computes the position so that the ball stays in its socket. `rotation` works for all connections, but
  fails if their axes don't fit to each other with it.
- The **positions** of two connectors that are connected are the same for studs and balls. A pin and its hole, an axle, a bar or a clip only share their axis: the positions differ by how deep one of
  them is in the other one, for example 10 units for a pin in the hole of a beam. That's not a mistake, `connected_to` says what is connected.

To turn a hinge that is already connected, use `rotate` in `edit_model` with the axis and position from `list_connectors` as `axis` and `center`, and
all pieces on one side of the hinge as `pieces`.

Limits:

- Within about 10 LDraw units of the axis of a joint, or 5 more than its radius, two connected pieces never overlap for LeoCAD, because a pin is inside of its hole. A hinge can be turned a little further than
  the real one before that is noticed.
- The data has no angles where click hinges click. Most of them are 22.5 degrees apart. LeoCAD also doesn't know how far a joint can turn, only when its halves are in each other.
- It uses `shadow.bin`, see [Checking a model](#checking-a-model). Without this file only some studs are known, and the tools say so.
- The search ends after about two seconds, 20,000 pairs of connectors or 1,000 places, such as on a large baseplate. The best places are tried first, and there is a warning or an error
  that says so. Name the connectors then.

### Mirroring pieces

The op `mirror` of `edit_model` flips pieces at a plane, for example to build the right side of a plane from the left one:
`{"op": "mirror", "pieces": [12, 13], "axis": [1, 0, 0], "center": [0, 0, 0], "copy": true}`. `axis` is the direction that is flipped, and `center`
is a point on the plane. Copies get the colors and steps of their originals, and new groups. The result is always a model
that can be built. Its object `mirrored` says what happened:

- Most parts are symmetric, so they are only turned and moved. If there is more than one way, the piece keeps its orientation.
- `swapped`: parts that have a left and a right version, such as wings and doors, are replaced with the other one.
  A submodel that isn't symmetric is replaced with a mirrored copy, for example `wing mirrored.ldr`. If the project already has a model
  that is its mirror image, that one is used. `new_models` has the names of the new ones. **They stay in the project after `undo`.**
- `nearly`: small details of the part are at the wrong side, such as the text on a motor.
- `print_not_mirrored`: the shape is right, but the print isn't, or not exactly. If there is a part with the sticker or the print for the other side, it's used.
  Decorated parts of the project are here too, because their picture is never mirrored. If the plain part has a version for the other side, the piece keeps its part and stays upright.
- `not_mirrored`: there is no part that looks like the mirror image. The piece is at the right place, in the orientation that comes closest. Replace or remove it.
- `skipped_flexible` and `skipped_animated`: hoses and other flexible parts, and pieces with key frames, don't change and are not copied.

There is a warning if any of the last five lists isn't empty. Each list has up to 100 pieces, and `<name>_count` the number if there are more. Pieces in a new model have
its name in `model`. LeoCAD compares the shapes of the parts to find out if they are symmetric, which takes a few milliseconds for
most parts, but can take a second for a large one.

### Coordinates, units and colors

All positions and rotations use LDraw units and axes: x points right, **y points
down** and z points back. A stud is 20 units wide, a brick is 24 units high and a
plate is 8 units high. The origin of most bricks is in the center of the top face
without the studs, so a brick that stands on the ground has y = -24. These are
the numbers of LDraw files, not the ones in the Properties panel of LeoCAD.

Colors are LDraw codes (`4`), names (`"Red"`) or RGB values (`"#FF8000"`). RGB values
are direct colors. This version of LeoCAD saves them in the usual LDraw form,
`0x2FF8000`, also in files that you change without a client. **Releases of LeoCAD up to
26.12, which don't have the MCP server, can't read this form in the lines of pieces.**
They show these pieces in a default color.

## Unsaved changes

- `new_project` and `open_project` fail if there are unsaved changes, unless the
  client sets `discard_changes`. `save_project`, `export` and `export_instructions` don't replace an
  existing file unless it sets `overwrite`, except for the file of the project
  itself. The tools never open a dialog.
- When a client that started LeoCAD with `--mcp-stdio` ends, LeoCAD exits too if
  everything is saved. **If there are unsaved changes the window stays open** as a
  normal LeoCAD window, and a new client can continue with it. It also stays open
  if you are using a dialog.
- **Many clients end the programs that they started a few seconds later**, and the
  window closes without a question. Your work isn't lost: LeoCAD writes a copy of a
  project with unsaved changes when the client disconnects, and again when it's asked
  to end (the signals SIGTERM, SIGINT and SIGHUP, or closing the console on Windows).
  This is also done if LeoCAD was started with `--mcp-http`, or if the server was already
  turned on in the preferences when it started.
- A dialog doesn't keep LeoCAD from ending when it gets such a signal: after the copy is saved it's closed as with *Cancel*. If a dialog of the system
  still doesn't close, for example because it asks if a file should be replaced, LeoCAD ends 5 seconds later without it, or 30 seconds later if it's
  writing building instructions. The exit status is 0, and 128 plus the number of the signal if LeoCAD didn't wait for the dialog.
  On Windows this is the same for Ctrl+C in the console. If the console is closed, Windows itself ends LeoCAD after about 5 seconds.
- LeoCAD handles a request to end after the tool that is running, which can take 10
  seconds or more for a very large `put_model`. If the client kills LeoCAD sooner there
  is no new copy.
- The next time you start LeoCAD without `--mcp-http` and `--mcp-stdio` it asks what to do
  with the copy, also if the server is on in the preferences. **Open** opens it as a
  project that was never saved, **Discard** deletes all copies and **Cancel** asks again
  the next time. The question doesn't stop you or the tools. If the project has unsaved changes when you
  click **Open**, LeoCAD asks what to do with them.
- With `--mcp-http` or `--mcp-stdio` there is no question, because there could be nobody to
  answer it. The path is written to standard error and is part of the answer of
  `get_project`, so that the assistant can tell you about it and open it for you.
  `save_project` to another file then removes the copy.
- The copies are files that only you can read, with names that start with
  `mcp-recovery-`. On Linux they are in `~/.local/share/LeoCAD Software/LeoCAD/`. The
  newest 5 are kept. The copy is removed if you close the window yourself.
- There is no copy of the latest changes if LeoCAD crashes or is killed without a
  warning (SIGKILL, or the Task Manager on Windows). Ask the assistant to save the
  project before you end the session.
- Closing the LeoCAD window works as always, the client then loses its connection.

## Limits

- A message can have 4 MiB. Send larger models one submodel at a time with
  `put_model`, or let the client write a file and use `import_models` or `open_project`.
- A description can have any text. If it begins with a word that LeoCAD reads as something else in the first line of a model (`FILE`, `NOFILE`, `!DATA`, `!LEOCAD`, `Name:` or `Author:`)
  it's saved as `0 // FILE ...`, and has the `//` when the file is opened again. Line breaks become spaces. In the text of `put_model` these lines are commands: use `0 // FILE ...` there too.
  The result has a warning if the name after `FILE` isn't the one of the model, or for a `!LEOCAD MODEL` command that doesn't exist anymore.
- `edit_model` accepts 100 operations per call, `get_model` returns up to 5000
  pieces per call, and pictures can have up to 2048 x 2048 pixels. Files of `export_instructions` can have more.
- A model can have any number of steps. Tools that show, read or insert a step accept
  at most one after the last one, and a call of `edit_model` can put pieces up to 10,000
  steps after it. Many files end the last step too, then the current step after opening them is the
  empty one behind it: new pieces go there, and the number of steps includes it.
- The timeline shows 10,000 steps, its last item has the pieces of all later ones. The
  other commands for steps work for all of them.
- Positions can have values up to 10,000,000.
- Models can be nested 250 levels deep, a model without submodels is one level. `put_model`, `import_models`, `edit_model` and `open_project` fail
  if there would be more, and so does opening such a file or adding such a submodel in the window.
- A model can have 500,000 submodels, and a submodel counts again for each copy of the models that use it: 20 models that each use the next one twice
  have a million. The same tools and the window refuse more. The parts in them don't count, a park with millions of parts in its sections is fine.
- If a picture would take minutes, copies in the same place are drawn once, then details are left out, and at last the smallest pieces, see
  [large-models.md](large-models.md#many-pieces-in-the-same-place). `get_snapshot` tells what is different. With `detail` set to `exact`, and for exported images and pages of the instructions, no pieces are left out; if there are too many for this, the tool fails and says so.
- `get_parts_list`, and `export` as CSV, HTML, BrickLink, POV-Ray, Wavefront, COLLADA or 3DS, look at each part one by one and accept
  15 million parts, including the ones in submodels, like `check_model`.
- If there is not enough memory for a tool it fails with a message, and LeoCAD goes on. The system can still end LeoCAD if it promises more
  memory than it has, as Linux does by default. The driver of the graphics card needs memory too, and can end LeoCAD if there isn't enough. This was seen with
  software OpenGL (llvmpipe) and a limit on the memory, in a picture after a file that was too large. The project that was open stays as it was, the file isn't kept in part.
  With Qt 6 the window can also stop to react when no memory is left, because Qt waits for threads that it couldn't start. LeoCAD doesn't answer clients then, and has to be killed (SIGKILL): SIGTERM isn't enough.
- Tools that change something run one at a time, no matter how many clients are connected, see [While a tool is running](#while-a-tool-is-running).
- Tools that change something can have to wait for you, see the next section.

## While you use LeoCAD

The assistant can always look at the project, but it can't change it at every moment:

| In LeoCAD | Tools that only read | Tools that change something or write files |
|---|---|---|
| Nothing special, or a window without a question such as *Find* or *Instructions* | work | work |
| *Preferences*, *Find Sets*, *About*, *Check for Updates*, the check before a BrickLink export or a window of *File > Render* (POV-Ray, Blender, eyesight-ng and their settings) is open | work | work |
| Another dialog, a question or a message is open | work | fail, and name the window that you have to finish or close |
| The building instructions are exported or printed | work | fail until it's done, and say for how long it's running |
| LeoCAD shows its progress for something else | work | fail until it's done |
| You drag something or hold a mouse button | work | fail until you release it |
| A menu is open | work | fail until it's closed |
| `check_model`, `suggest_steps` or `export_instructions` of a client is running | work, but not a second one of these | fail until it's done |
| You typed a number or a text in the properties and are still in the field | work | fail until you press Return or Escape, or leave the field |

- If another program changes the file of the project, LeoCAD asks if you want to reload it. This can also be the
  assistant, if it writes the file instead of using the tools. The question doesn't stop you or the tools, and nothing
  is reloaded without you. If you have changes that aren't saved, you can also save them to another file. The project counts as changed from then on, `get_project` has `file_changed`, its `modified_reason` is `file_changed` if there are no edits and `edits` if there are, and `save_project`
  doesn't replace the file unless the client sets `overwrite`. The question goes away if the project is
  saved or another one is opened.
- LeoCAD can be built with a Python console (`CONFIG+=python`, off by default). It belongs to you alone: no tool reaches it, nothing in a project
  or in an argument of a tool is run, and scripts are only run from the console, with *Run Python Script* in its menu, or with `--script` on the command line, which can't be
  combined with `--mcp-stdio`. The questions of a script are dialogs like any other.
- The dialogs that don't stop the tools still block the main window for you. If you want to undo something that the assistant
  does meanwhile, close the dialog first.
  - A picture that is being rendered shows the model as it was when you pressed *Render*.
    If you render all cameras and the assistant changes something meanwhile, the cameras that are left are not rendered, and a message says so.
  - If the model changed while the check for BrickLink was open, *Export Anyway* and *Select Pieces* first show the new list,
    and do nothing until you press them again.
- `suggest_steps` only reads if it doesn't have `apply`.
- The tools never close a dialog and never answer a question for you. If the assistant says that a window is
  in its way, finish or close that window.
- `get_project` has a `state` for clients: `accepts_changes`, and if it's false the `reason` (`exporting`, `dialog`, `progress`,
  `mouse`, `menu`, `editing`, `tool`, `no_window` or `no_project`), and a `message`. `dialog` is the name of the dialog that is open, also of one that doesn't stop the tools. `window` is `open`, `minimized`,
  `hidden` or `none`.

Some things stay forbidden on purpose, because they protect your work:

- Changes during a drag, while a menu is open or while something is typed in the properties: you would lose what you are doing, or get something else than you see.
- Changes while a dialog is open whose result belongs to the model, such as *Array*, *Properties*, *Submodels* or the choice of a file. The dialog would work with pieces that are gone.
- `new_project` and `open_project` if there are unsaved changes, unless the client says that you agreed to lose them.
- `save_project` over a file that another program changed, unless the client says so.
- Closing a dialog or answering a question. Only you can do that.

### While a tool is running

Most tools need a few milliseconds. While one of them runs the window doesn't react, and the calls of other clients wait for it.

`check_model` and `suggest_steps` can take minutes for a large model, so they work in the background:

- You can go on in the window. The status bar shows the tool after a second, with a button to cancel it.
- All clients still get answers, also to `ping` and `tools/list`, and all tools that only read work. `state` of `get_project` has the reason `tool`, and
  `tool` with the `name`, the `seconds` that it's running and, if they are known, how much is `done` of the `total`.
- Tools that change something, and a second tool that takes long, fail with a message that names the running tool. They are not put in a queue: only calls that arrive in the first half second
  of the running tool wait for it, until this half second is over, and later ones fail at once. Send calls that need the result of another one after its reply.
- If the model or one of its submodels changes meanwhile, the tool ends with an error that says so, because its result would be wrong. Views, cameras, the selection and other models don't matter.
- `suggest_steps` with `apply` changes the model at the end, in one go and as one undo step. If you are in the middle of something then, see the table above, it fails and changes nothing.
  It can't be canceled anymore from that moment on: a client that cancels or disconnects a little later doesn't get a reply, but the steps are changed. With 20,000 pieces this is about 0.3 seconds
  after the call. `undo` takes it back.
- The model is read in one go at the start, and LeoCAD doesn't answer during that time: about half a second for `check_model` with 10 million parts, and 2 seconds for `suggest_steps` with 200,000 parts in one model. Applying the steps of that one takes 3 to 4 seconds.

`export_instructions` draws one page after the other, and everything else can happen between two pages. The same rules apply, with these differences:

- `done` and `total` of the `state` are pages, and the status bar shows them too. The window and other clients wait for the page that is being drawn, usually a tenth of a second to half a second, but longer if there are thousands of parts on it.
- Any change of the project ends it, also in other models, in the settings of the pages and in the colors. While you drag something or type in the properties no page is drawn.
- The files appear when all pages are done. There are none if it ends early, and files that should have been replaced are still there.

`open_project`, `import_models` and `put_model` change what the window shows, so the window doesn't react until they are done. Clients can still find out what is going on:

- While the models are read, LeoCAD looks at its connections about 20 times a second, beginning after half a second. `ping`, `initialize` and `tools/list` work, and `get_project` returns only its `state`. All other tools
  fail at once with a message that names the running tool.
- If the client cancels the request or is gone, nothing is changed, and the project from before stays open.
- When all models were read, the project is replaced in one go. Nothing is answered during that time and it can't be canceled anymore, for example about 3 of 8 seconds for a file with a million pieces in 100 models, and 8 of 12 seconds for half a million in a single model.

A tool doesn't outlive its client. It stops without a result if the client

- sends `notifications/cancelled` with the id of the request, on standard input or in the same HTTP session: the request and the notification must have the same `Mcp-Session-Id` header. Without
  this header the notification does nothing, so clients that don't use sessions have to close the connection;
- closes the HTTP connection of the request, or deletes its session;
- closes the standard input of LeoCAD or ends, after a second for the replies that are almost done. If the project has unsaved changes the window stays open and there is a copy of the project, see
  [Unsaved changes](#unsaved-changes), also if this happens during `suggest_steps` with `apply`.

Closing LeoCAD stops it too. Calls in a JSON-RPC batch are the exception, they run one after the other and nothing else is answered until all of them are done.

## Security

A connected client can do a lot with your account:

- **It can read and write files.** `open_project` and `import_models` read LDraw and BrickLink Studio files, and
  `save_project`, `export` and `export_instructions` write files, at any path that the client names and
  that you have access to, with the same rights as LeoCAD itself.
- It can see, change and discard the project that is open.

It can't use these ways to reach other files:

- Only parts of the library and models of the project can be placed by a tool, by
  their name. A path is an error, and so is a file that the project already uses. The
  name of a model that doesn't exist yet, such as `roof.ldr`, becomes a placeholder until
  the model is created, with a warning. No file with that name is read. `edit_model`
  doesn't accept unknown names that end in `.dat`, `put_model` and `import_models` also make them
  placeholders.
- `get_ldraw` doesn't return the contents of other files that the project uses, or embedded pictures.
- A link is refused if it leads to a file of another type than the ones that the tool
  accepts. Links to folders and to other models work.
- `put_model` doesn't accept lines that load textures, unless they were already in the model that is
  replaced, or their picture is embedded in the project. `import_models` leaves these lines out.
- `decorate_part` only reads files that end in `.png`, `.jpg` or `.jpeg` and are a picture of this type. The picture
  gets into the project, so a client can get a copy of it with `save_project` or see it with `get_snapshot`.

There are limits to this:

- **If you save a project that still has placeholders and open it again, LeoCAD loads the
  files with these names that are next to the project**, like for all models. A client
  can do both with `save_project` and `open_project`.
- A file is a model if its name ends in `.ldr`, `.mpd` or `.dat`. If a client names such a
  file it's read, no matter what is in it. This includes hard links to other files.

So only turn the server on for clients that you trust, and turn it off when you
don't need it. What LeoCAD does to keep others out:

- The server is off until you enable it. `--mcp-stdio` also enables it for that
  run.
- It only listens on 127.0.0.1, other computers can't connect.
- Requests must have a local `Host` header with the right port, and web pages of
  other sites are rejected by their `Origin` header.
- **With `--mcp-http` or the preference, and without a token, every program and every user on
  this computer can control LeoCAD**, and so read and write files with your rights. Set
  a token to prevent this, in the preferences or in the `LEOCAD_MCP_TOKEN` environment
  variable, which overrides the one in the preferences. Clients must send it in the
  header `Authorization: Bearer YOUR_TOKEN`.
- With `--mcp-stdio` there is always a token. If you didn't set one, LeoCAD creates a
  random one that is only valid for this run.
- Programs without the token can't take up all connections. There are 16 at a time. A
  connection has 5 seconds to send the headers of a request with the token, and if there is no
  room for a new one, the connection that waits for the longest time without the token is
  closed. Connections of clients that sent the token are never closed for others, whether they
  wait for a tool or not. If all 16 belong to such clients, a new one gets status 503.
  Without a token every program is a client. Then a connection is closed after 5 seconds without a request, and one that isn't waiting for a tool can be closed
  for a new one. Clients connect again for their next request. A program on this
  computer that opens connections all the time can still slow LeoCAD down, or be faster than a
  client that needs a while to send its request after it connected.

While the server is on, LeoCAD writes its token and process id to a file that is named
after the port, for other LeoCAD processes that you start with `--mcp-stdio`. They need no
configuration, and only use a server that has this file. The file also has a random secret
that is never sent: the server must answer a random challenge with a code (HMAC-SHA256)
that is calculated from this secret and the port. Until the answer is right the other
process sends neither the token nor a message, so a program that took the port after
LeoCAD was closed or crashed gets nothing. The file is removed when the server stops, or
by the next process that finds out that the LeoCAD that wrote it is gone:

- On Linux it's in `leocad-mcp` in the folder `$XDG_RUNTIME_DIR`, or in
  `~/.local/share/LeoCAD Software/LeoCAD/` if there is none. On macOS it's in
  `leocad-mcp` in `~/Library/Application Support/LeoCAD Software/LeoCAD`. Only you can read it,
  and it's not used if the owner or the permissions are wrong.
- On Windows it's in `mcp` in the local application data of LeoCAD, below
  `%LOCALAPPDATA%`. It has the default permissions of your profile, which other users
  except administrators can't read.

Programs that run with your account can read this file, and also the settings of
LeoCAD, which have the token of the preferences as plain text.

## Troubleshooting

LeoCAD writes messages that start with `MCP:` to standard error, most clients keep
them in a log.

- **"Could not listen on 127.0.0.1:3845".** Another program, or another LeoCAD, has
  the port. Close it, or choose another port in the preferences or with
  `--mcp-port`, and use the same one in the client.
- **The client can't connect over HTTP.** Check that the status bar shows `MCP :3845`
  and that the port is the same. Status 401 means that the token is missing or
  wrong, 403 that the address isn't local.
- **"The server at ... is not an instance of LeoCAD that was started by this user".**
  The port is used by another user, by another program or by an older LeoCAD. Close it or
  use another port. This also happens if LeoCAD can't write the file with its token, see
  [Security](#security).
- **"LeoCAD ... is running at port ... but it doesn't answer".** It's busy, or stopped. Look at
  its window. The next calls work when it answers again. If the client gave up, restart the MCP server in it.
- **"Could not reach LeoCAD ... it was probably closed".** The window that the client
  was using is gone. Start LeoCAD with its MCP server again on the same port, or
  restart the MCP server in the client to open a new window.
- **The client starts LeoCAD but no window appears.** Another LeoCAD has the port and
  is used instead. On a computer without a display only forwarding works.
- **Two windows open.** Two clients started LeoCAD at the same moment, before either
  one had the port. Close one of them and restart its client.
- **Only a few parts are found.** The parts library is missing, see
  https://www.leocad.org for how to install it.
