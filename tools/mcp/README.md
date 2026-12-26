# Large models over MCP

These scripts use the [MCP server](../../docs/mcp.md) of LeoCAD without an AI client. They need Python 3, and
`voxels2mpd.py` and `grid_check.py` also need numpy.
`leocad_client.py` is the part that they share.

- [`mpd_import.py`](#importing-a-file) sends a file of any size to LeoCAD.
- [`voxels2mpd.py`](#building-voxels-with-plates) builds colored voxels with plates and tiles.
- [`grid_check.py`](#checking-a-file-without-leocad) looks for overlapping and loose plates in a file.
- [`bench.py`](#benchmark) measures how LeoCAD handles large models.

## Importing a file

```sh
# Into the LeoCAD that is open
tools/mcp/mpd_import.py city.mpd
# Without a window, needs xvfb-run
tools/mcp/mpd_import.py city.mpd --start build/release/leocad --library library.bin --snapshot city.png --save /path/of/new/city.mpd
```

- Each `0 FILE` section of the file is one call of `put_model`, or of `import_models` if it's too large for a message. Submodels are sent before
  the ones that use them. A model that contains itself is an error, and nothing is sent.
- The file is read line by line, then one section at a time, so the script only needs memory for the largest section, about three times
  its size.
- Models that are already in the project with the same number of pieces are left out, without comparing the pieces. If an import was stopped, start it
  again. Models with another number of pieces are only replaced with `--replace`. A part with drawn geometry that is already in the project is always left
  out, also if it's a different one in the file.
- Lines before the first `0 FILE` don't belong to a model and are left out with a warning.
- All comments stay as they are, also the ones of other programs. A section with drawn geometry becomes a part in the project.
  Embedded data (`0 !DATA`) is left out with a warning.
- With `--save` and an empty project, the first model of the file becomes the main one. Otherwise the models are added to the project
  that is open.
- `--check` also looks for overlapping and loose parts with the `check_model` tool.
- At the end it compares the number of parts in LeoCAD with the file, and exits with 1 if they are different. `--out` writes the
  time and the memory of each step to a JSON file.

- If the server of LeoCAD has a token, set the `LEOCAD_MCP_TOKEN` environment variable. It's used instead of `--token`, because all users of the
  computer can see the options in the list of processes. A LeoCAD that a script starts gets a new token for each start, so that no other program can use
  its server.

## Building voxels with plates

```sh
tools/mcp/voxels2mpd.py v.raw meta.json city.mpd
tools/mcp/mpd_import.py city.mpd --check
```

- A voxel is as large as a 1x1 plate. `v.raw` has one byte for each of them, in the order `x + NX * (y + NY * z)` with z up: 0 if it's empty,
  or an index in the palette. `meta.json` has `"dim": [NX, NY, NZ]` and `"pal": [null, {"color": "#rrggbb"}, ...]` with up to 254 colors.
- Each layer gets the largest pieces that fit, preferably on several pieces of the layer below and not with joints above each other.
  Voxels with nothing on top become tiles, `--no-tiles` keeps the studs. Voxels that can't be seen can have the color of
  a piece next to them.
- Then the pieces that studs don't connect to the ground are joined with their neighbors: other pieces in the same
  layer, a plate below them, a tile on top, or a piece that covers another color. If there is nothing next to them, they stand on a
  column of transparent plates. The output says how often each of these was needed, because they can change how the model looks.
- The ground is the lowest layer that isn't empty.
- The pieces are in sections of at most 2,000 that are next to each other, and these in fields of about 50 sections.
- `check_model` agrees that nothing is loose or overlaps, and that every piece is held. It needs `shadow.bin` next to the library for that,
  without it the underside of most plates [is unknown](#with-the-connection-library).

A block of 64 x 64 x 40 voxels with a hole, a tunnel and an overhang becomes 4,860 pieces in 0.3 s. A landscape with houses and 5.7 million
voxels becomes 490,755 pieces in 105 s, nearly all of it for the 2,598 groups that were loose at first.

## Checking a file without LeoCAD

```sh
tools/mcp/grid_check.py city.mpd
tools/mcp/grid_check.py city.mpd --model tower.ldr --ground -56
```

- A second opinion on `check_model` that shares no code with it. It puts the parts of a model and its submodels in a grid of studs and plates, then
  looks for cells that two parts need and for parts that no stud connects to the ground. It exits with 1 if it finds any.
- It only knows rectangular plates, tiles and bricks without a pattern, upright and in quarter turns. Other parts, and the ones that are between the
  cells of most of the parts, are counted but not checked. Check a submodel that is between the cells with `--model`.
- Pieces that a later step hides are checked too. If there are overlaps, the number of loose parts is only approximate.
- A cell needs 4 bytes: the grid is as large as the bounding box of the model, also where it's empty.

## Benchmark

`bench.py` measures how LeoCAD handles large models that a client builds through the
MCP server. It needs `xvfb-run` and a parts library. If `gdb` is installed it also samples what LeoCAD does in calls that take longer
than 5 seconds.

```sh
tools/mcp/bench.py --binary qt5=build/qt5/app/build/release/leocad --binary qt6=build/qt6/app/build/release/leocad \
    --library library.bin --work /path/with/space --out result.json
tools/mcp/bench.py --binary qt6=build/release/leocad --library library.bin --out result.json --nested 100000 --flat 50000
```

- **nested** projects have sections of 2,000 plates (1x1, 1x2, 2x2 and 2x4, 48 colors, half of them direct
  colors), 50 sections in a field and the fields in the root. Each call of `put_model` sends one model, the
  root is last. All sections are different, so nothing is shared between them except the parts.
- **flat** projects are one model with a step after every 100 plates. They are opened from a file,
  because one message can't be that large.
- The models are always the same. The plates of a section are in full layers on top of each other, the
  sections stand next to each other and aren't connected.
- Each LeoCAD has its own configuration in the work folder, a free port and an X server of its own.
  Everything is drawn by **software OpenGL**, a graphics card is a lot faster.
- A phase that takes longer than `--limit` (20 minutes), or leaves less memory free than `--min-free`
  (3 GB), ends LeoCAD and becomes a part of the result.
- The JSON file has more than the table: memory after each phase and the samples. The samples stop
  LeoCAD for a moment, use `--no-samples` for exact times. They also need a LeoCAD that all programs of the user can debug, the
  other scripts never start it like that.
- The phases `window`, `orbit`, `orbit_near` and `click` open the window of LeoCAD in its X server and use the mouse: they turn the camera
  around the whole model and around a closer part of it, then click on a piece. LeoCAD writes the time of each frame to the file in the
  `LEOCAD_FRAME_LOG` environment variable, that's where `view_frames` and `slowest_frame` of the other phases are from too.
- `--window` only measures opening a project, the window, a snapshot and an edit.

"Until it answers after that" is the time until a `ping` is answered right away again, because LeoCAD updates
its window after the call. The largest nested project needs about 9 GB of memory for LeoCAD, and about
1 GB in the work folder.

### Baseline

2026-12-25 and 26, commit ad54be7c, before the faster list of pieces. Intel Core Ultra 5 335 (8 threads), 30 GB, Linux 7.0,
Qt 5.15.18 and Qt 6.10.2, software OpenGL (Mesa under Xvfb). All data is in `bench-baseline.json`. The phase `get_project` was
added before the largest runs. The smaller runs waited for `get_project` instead of `ping`, which makes no
difference at these sizes.

| Seconds, Qt 5 / Qt 6 | nested, 100,000 | nested, 1,000,000 | nested, 10,000,000 | flat, 50,000 | flat, 200,000 |
|---|---|---|---|---|---|
| Import: all `put_model` calls | 2.2 / 2.2 | 23 / 24 | 276 / 234 | - | - |
| - median of a call | 0.03 / 0.03 | 0.03 / 0.03 | 0.03 / 0.03 | - | - |
| - 95th percentile | 0.03 / 0.03 | 0.03 / 0.03 | 0.04 / 0.03 | - | - |
| - slowest call, the root | 0.72 / 0.72 | 7.2 / 7.7 | 72 / 70 | - | - |
| Open the generated file | - | - | - | 3.6 / 3.7 | 90 / 94 |
| Until it answers after that | 1.4 / 1.4 | 14.5 / 15.3 | 152 / 147 | 2.9 / 2.8 | 11.0 / 11.1 |
| `get_project` | - | - | 0.30 / 0.34 | - | - |
| `get_model` with `summary` | 0.09 / 0.04 | 0.37 / 0.31 | 3.1 / 3.0 | 0.02 / 0.04 | 0.07 / 0.06 |
| `save_project` | 0.24 / 0.18 | 2.0 / 1.6 | 32 / 18.5 | 0.11 / 0.16 | 0.46 / 0.32 |
| `get_snapshot` | 2.9 / 2.9 | 27 / 30 | 277 / 279 | 1.5 / 1.5 | 6.8 / 6.6 |
| `edit_model`, add a piece | 0.75 / 0.73 | 8.1 / 8.5 | 83 / 87 | 1.6 / 1.6 | 7.7 / 7.1 |
| `undo` | 0.72 / 0.71 | 7.6 / 8.2 | 78 / 79 | 1.6 / 1.6 | 7.4 / 7.1 |
| `insert_step` | - | - | - | 1.6 / 1.6 | 7.0 / 7.0 |
| `undo` | - | - | - | 1.8 / 1.8 | 10.8 / 10.8 |
| Move 40,000 pieces to another step | - | - | - | 1.6 / 1.6 | 6.4 / 7.0 |
| `undo` | - | - | - | 1.8 / 1.9 | 7.3 / 7.9 |
| `open_project` of the saved file | 3.5 / 3.5 | 35 / 37 | 362 / 352 | 3.6 / 3.8 | 93 / 92 |
| Until it answers after that | 6.0 / 6.0 | 54 / 56 | 513 / 536 | 2.9 / 2.8 | 11.1 / 11.8 |
| File in MB | 5 / 5 | 49 / 49 | 486 / 486 | 2 / 2 | 10 / 10 |
| Peak memory in MB | 545 / 529 | 1116 / 1149 | 8371 / 8468 | 576 / 606 | 1017 / 1047 |

#### Bottlenecks

By the time that they cost in these runs. The functions are the ones that the samples of `gdb` were in.

1. **Drawing, about 7 µs for each piece in each frame**: `lcScene::DrawOpaqueMeshes`, called by `lcView::OnDraw`. Each
   piece is at least one draw call, also in a submodel. A frame takes 0.7 s with 100,000 pieces, 7 s with
   1 million and 70 s with 10 million, and LeoCAD can't do anything else in this time. Nearly all of the time of
   `edit_model`, `undo`, `get_snapshot` and of the waiting after a project was opened is this.
2. **More frames than needed.** `get_snapshot` takes as long as 4 frames, and opening a project draws about 10
   before LeoCAD is idle again.
3. **Opening a model with many pieces is quadratic**: `lcModel::AddPiece` in `lcModel::LoadLDraw` compares the step of a new
   piece with the ones of all other pieces. 200,000 pieces in one model take 25 times as long as 50,000.
   Sections of 2,000 pieces don't notice it.
4. **Selecting many pieces is worse than quadratic**: `lcTimelineWidget::Update` selects one item after the other. In a
   model with 10,000 pieces, selecting 1,000 takes 1.4 s, 2,500 take 5.4 s and 5,000 take 29 s (measured
   separately with Qt 6).
5. **Undo of a change that moves many pieces to another step**: `lcTimelineWidget::Update` moves the items one by one. In a model with
   200,000 pieces this adds 2 to 4 s to the time of the frame.
6. **Saving**: `lcFormatValue`, called by `lcPiece::SaveLDraw`, about 2 to 3 µs for each piece.
7. **`get_project` and `list_models` go through all pieces** to find the last step of each model (`lcModel::GetLastStep`), 0.3 s
   with 10 million pieces.

LeoCAD uses about 600 bytes of memory for each piece, and up to 850 while it opens a file.

**Pictures of a whole project with 1 million pieces or more have no colors.** Each piece is smaller than a few
pixels, so the only thing that is left are the lines of its edges, which are nearly as dark as the
background.

### After the faster list of pieces

2026-12-26, commit 99fbfbb9, same machine and options, still software OpenGL. All data is in `bench-after.json`. The
differences of a few percent are noise, only the time to open a flat model changed.

| Seconds, Qt 5 / Qt 6 | flat, 50,000, before | after | flat, 200,000, before | after |
|---|---|---|---|---|
| Open the generated file | 3.6 / 3.7 | 1.9 / 1.9 | 90 / 94 | 7.4 / 7.4 |
| Until it answers after that | 2.9 / 2.8 | 2.8 / 2.8 | 11.0 / 11.1 | 10.8 / 10.8 |
| `get_project` | - | 0.01 / 0.00 | - | 0.02 / 0.02 |
| `get_model` with `summary` | 0.02 / 0.04 | 0.04 / 0.02 | 0.07 / 0.06 | 0.14 / 0.14 |
| `save_project` | 0.11 / 0.16 | 0.16 / 0.09 | 0.46 / 0.32 | 0.40 / 0.32 |
| `get_snapshot` | 1.5 / 1.5 | 1.5 / 1.5 | 6.8 / 6.6 | 6.0 / 6.2 |
| `edit_model`, add a piece | 1.6 / 1.6 | 1.6 / 1.6 | 7.7 / 7.1 | 6.3 / 6.3 |
| `undo` | 1.6 / 1.6 | 1.6 / 1.6 | 7.4 / 7.1 | 6.4 / 6.5 |
| `insert_step` | 1.6 / 1.6 | 1.6 / 1.6 | 7.0 / 7.0 | 6.6 / 6.7 |
| `undo` | 1.8 / 1.8 | 1.8 / 1.8 | 10.8 / 10.8 | 10.8 / 10.0 |
| Move 40,000 pieces to another step | 1.6 / 1.6 | 1.6 / 1.6 | 6.4 / 7.0 | 6.3 / 6.4 |
| `undo` | 1.8 / 1.9 | 1.8 / 1.9 | 7.3 / 7.9 | 7.3 / 7.4 |
| `open_project` of the saved file | 3.6 / 3.8 | 1.9 / 1.9 | 93 / 92 | 7.4 / 7.6 |
| Until it answers after that | 2.9 / 2.8 | 2.8 / 2.8 | 11.1 / 11.8 | 10.9 / 10.9 |
| File in MB | 2 / 2 | 2 / 2 | 10 / 10 | 10 / 10 |
| Peak memory in MB | 576 / 606 | 602 / 632 | 1017 / 1047 | 912 / 1036 |

The pieces of a model are in `lcPieceList` now. It is sorted by the step that shows a piece, so the place for a new
piece is the end of the list or found with a binary search, and it has a map to find a piece by its id.
Opening 200,000 pieces in one model is 12 times as fast. The time is now in proportion to the number of pieces.

Nested projects were not slowed down by the list, because each section has only 2,000 pieces.

| Seconds, Qt 5 / Qt 6 | nested, 1,000,000, before | after | nested, 10,000,000, before | after |
|---|---|---|---|---|
| Import: all `put_model` calls | 23 / 24 | 22 / 23 | 276 / 234 | 254 / 229 |
| - median of a call | 0.03 / 0.03 | 0.03 / 0.03 | 0.03 / 0.03 | 0.03 / 0.03 |
| - 95th percentile | 0.03 / 0.03 | 0.03 / 0.03 | 0.04 / 0.03 | 0.05 / 0.03 |
| - slowest call, the root | 7.2 / 7.7 | 7.2 / 7.8 | 72 / 70 | 70 / 70 |
| Until it answers after that | 14.5 / 15.3 | 14.5 / 14.4 | 152 / 147 | 153 / 152 |
| `get_project` | - | 0.04 / 0.04 | 0.30 / 0.34 | 0.21 / 0.22 |
| `get_model` with `summary` | 0.37 / 0.31 | 0.38 / 0.36 | 3.1 / 3.0 | 3.2 / 3.0 |
| `save_project` | 2.0 / 1.6 | 2.1 / 1.6 | 32 / 18.5 | 49 / 18.4 |
| `get_snapshot` | 27 / 30 | 27 / 27 | 277 / 279 | 283 / 287 |
| `edit_model`, add a piece | 8.1 / 8.5 | 7.8 / 7.9 | 83 / 87 | 81 / 87 |
| `undo` | 7.6 / 8.2 | 7.6 / 7.8 | 78 / 79 | 77 / 82 |
| `open_project` of the saved file | 35 / 37 | 33 / 35 | 362 / 352 | 353 / 340 |
| Until it answers after that | 54 / 56 | 52 / 56 | 513 / 536 | 520 / 525 |
| File in MB | 49 / 49 | 49 / 49 | 486 / 486 | 486 / 486 |
| Peak memory in MB | 1116 / 1149 | 1097 / 1130 | 8371 / 8468 | 8371 / 8467 |

#### What still takes more than linear time

Measured with Qt 6. The time of a frame is in all of these numbers, it's the time of an edit of a single piece.

| Operation | Smaller | Larger | Frame | Function |
|---|---|---|---|---|
| Select 2,500 / 5,000 of 10,000 pieces | 5.4 s | 29 s | 0.35 s | `lcTimelineWidget::Update`, `QTreeWidgetItem::setSelected` for each item |
| Remove a piece with 10,000 / 20,000 groups of 2 pieces | 2.5 s | 15 s | 1.1 / 2.6 s | `lcModel::RemoveEmptyGroups` goes through all pieces for each group |
| Undo of moving 40,000 / 100,000 pieces to the last step, with 40,000 / 200,000 pieces | 1.4 s | 7.9 s | 1.3 / 5.8 s | `lcTimelineWidget::Update`, `QTreeWidget` moves the rows one by one |
| Undo of `insert_step` with 40,000 / 200,000 pieces | 1.4 s | 9.9 s | 1.3 / 5.8 s | the same |

An earlier measurement had 5.8 s for the undo of a step change with 40,000 pieces. That couldn't be repeated here, neither before nor
after the change.

These are linear, but a frame or a pass through all pieces is too slow for 10 million of them:

| | 1,000,000 | 10,000,000 |
|---|---|---|
| Frame (`lcScene::DrawOpaqueMeshes`), about the time of `edit_model` | 7.9 s | 87 s |
| Save (`lcPiece::SaveLDraw`, `lcFormatValue`) | 1.6 s | 18 s |
| Summary | 0.36 s | 3.0 s |
| `get_project` (`lcModel::GetLastStep`) | 0.04 s | 0.22 s |

`lcModel::UpdatePieceData` searches the list of the updated models for each piece, which would be quadratic in the number of models, but
projects with 2,500, 5,000 and 10,000 models of 2 pieces didn't show it: opening took 0.3, 2.0 and 3.8 s, an edit 0.1, 0.2 and 0.3 s.
`Project::GetRequiredPieceData` was in the samples while saving and opening, but the code goes through
the pieces only once and sorts them, and the times of these phases are linear. The state of the pieces that is saved for undo didn't show up either.

#### Is this usable?

- **1 million pieces**: import (23 s), save (2 s) and opening the file (35 s, and nearly a minute until the window is updated)
  work. With software OpenGL each change of the view takes 7 s, so the window can't be used, and a picture takes 27 s.
- **10 million pieces**: import (4 minutes), save (up to 50 s) and opening (6 minutes, and 9 more for the window) finish and need 8.5 GB of
  memory. Each frame takes more than a minute and a picture nearly 5, so this isn't usable for more than building a file.
- In both cases drawing is what's in the way: one draw call for each piece, and more frames than needed. This has changed since then, see below.

### After the renderer for large projects

2026-12-26, before: commit 9b894c1a, after: commit 265b599a, same machine, 800x600 pixels. [docs/large-models.md](../../docs/large-models.md) describes the
change. All data is in `bench-renderer.json`. These times are for a window with the whole model in its view. The older tables were measured with
the camera of a new project, which only sees a part of it, so an edit was faster there.

Software OpenGL:

| Seconds, Qt 5 / Qt 6 | nested, 100,000, before | after | nested, 1,000,000, before | after | nested, 10,000,000, after |
|---|---|---|---|---|---|
| Frame while the camera turns, median | 2.8 / 2.8 | 0.014 / 0.014 | 25 / 25 | 0.014 / 0.015 | 0.058 / 0.057 |
| - draw calls | 300,005 | 55 | 3,000,005 | 505 | 5,005 |
| Frame with a closer camera, median | 2.8 / 2.8 | 0.052 / 0.054 | 25 / 25 | 0.020 / 0.022 | 0.078 / 0.077 |
| - draw calls | 300,005 | 3,426 | 3,000,005 | 505 | 4,997 |
| Click on a piece, until it's selected and drawn | 13 / 13 | 0.72 / 0.82 | 31 / 58 | 0.30 / 0.27 | 0.17 / 0.13 |
| `open_project` | 3.5 / 3.5 | 0.63 / 0.65 | 31 / 32 | 5.5 / 5.5 | 53 / 54 |
| Until it answers after that | 5.5 / 5.5 | 0.0 / 0.0 | 49 / 50 | 0.68 / 0.70 | 5.3 / 5.3 |
| `edit_model`, add a piece | 7.8 / 7.8 | 0.32 / 0.39 | 30 / 31 | 0.10 / 0.09 | 0.27 / 0.27 |
| `undo` | 7.9 / 7.8 | 0.27 / 0.31 | 31 / 31 | 0.19 / 0.17 | 0.43 / 0.44 |
| `get_snapshot` | 1.5 / 1.5 | 0.10 / 0.09 | 13 / 13 | 0.12 / 0.14 | 0.30 / 0.28 |
| Peak memory in MB | 677 / 690 | 589 / 609 | 1306 / 1329 | 1098 / 1126 | 6380 / 6459 |

- The slowest single frame of a turning camera takes 0.03 s with up to 1 million pieces and 0.11 s with 10 million, and with a closer camera up to 0.15 s, because sections
  need new geometry.
- 100,000 pieces are slower than 1 million in some rows because the camera is closer, so more of them are drawn piece by piece.
- 10 million pieces were not measured again before the change, each frame would take about 4 minutes. The tables above have 81 to 87 s for `edit_model`, 280 s for `get_snapshot`, 340 to
  360 s for `open_project`, 520 s until it answers after that, and 8.4 GB.
- All of this is from `bench.py --window`. The complete benchmark, `after-qt5` and `after-qt6` in the file, also has the import: 14 s with 1 million and 143 s with 10 million pieces
  instead of 22 and 230 to 250 s, and LeoCAD answers less than a second after it. The root takes 0.06 s and 0.16 s instead of 7 and 70 s. `check_model` has the largest peak, 8.1 GB with 10 million pieces.
- The first edit after `save_project` takes longer, 2.5 s with 10 million pieces, because LeoCAD reads the saved file to find out if another program changed it
  (`Project::CheckForFileChanges`).
- An edit draws one frame. Opening a project draws one that creates the simplified geometry (1 s with 10 million pieces), and one or two cheap ones
  when the pictures of the parts list are ready.

Flat projects have all pieces in the model that is edited, and these are still drawn piece by piece:

| Seconds, Qt 5 / Qt 6 | flat, 50,000, after | flat, 200,000, before | after |
|---|---|---|---|
| Frame while the camera turns, median | 0.68 / 0.68 | 5.3 / 5.2 | 2.6 / 2.6 |
| - draw calls | 50,005 | 600,005 | 200,005 |
| Click on a piece | 0.74 / 0.84 | 11 / 11 | 5.5 / 5.5 |
| `open_project` | 1.1 / 1.2 | 7.0 / 7.1 | 4.3 / 4.4 |
| Until it answers after that | 1.4 / 1.4 | 10 / 10 | 5.3 / 5.4 |
| `edit_model`, add a piece | 0.84 / 0.86 | 5.6 / 5.6 | 3.0 / 3.1 |
| `get_snapshot` | 0.76 / 0.82 | 2.8 / 2.8 | 2.7 / 2.7 |

A graphics card, the one in the processor (Mesa, Intel Graphics, Panther Lake). It was measured without a window on the desktop: LeoCAD ran under Xvfb, and a
small library that isn't in the repository gave Qt an off-screen EGL surface of the card instead of the one of the X server. Nothing waits
for the screen, so these are not the times that a monitor shows. Medians of 12 frames, nested projects with Qt 6:

| Seconds | 1,000,000, before | after | 10,000,000, after |
|---|---|---|---|
| Frame while the camera turns | 0.68 | 0.01 to 0.025 | 0.033 |
| Click on a piece | 2.0 | 0.05 | 0.05 |
| `open_project` | 10.3 | 5.5 | 54 |
| Until it answers after that | 4.7 | 0.3 | 2.9 |
| `edit_model`, add a piece | 1.2 | 0.08 | 0.36 |
| `get_snapshot` | 0.90 | 0.09 | 0.22 |

100,000 pieces take 5 ms for a frame, and 9 to 22 ms if the camera is so close that 35,722 draw calls are needed.

### Checking a model

`check_model` with the nested projects, 2026-12-26, commit 97208e92, same machine. The time is nearly in proportion to the number of pieces.

| Qt 5 / Qt 6 | 100,000 | 1,000,000 |
|---|---|---|
| Seconds | 0.26 / 0.26 | 3.7 / 3.3 |
| Peak memory of LeoCAD in MB, before | 442 / 460 | 1082 / 1097 |
| Peak memory of LeoCAD in MB, after | 470 / 501 | 1370 / 1384 |

### A real park

The Sydney Opera House of GlowBricks, 2026-12-26, same machine. The export of GlowBricks has 685 models with 1,250,000 parts, 61 MB. The house
with 1,232,331 of them is in its place, and the 23 models around it are next to it in their own size, because the scene of the park shows them enlarged.

| Qt 5 / Qt 6 | Seconds | Peak memory of LeoCAD in MB |
|---|---|---|
| Export of GlowBricks to one file | 2.7 | 659, Node.js |
| `mpd_import.py`: read the file | 0.5 / 0.5 | |
| - 685 calls of `put_model` | 30 / 31 | |
| - of these the root, which draws the window | 11.8 / 12.7 | |
| - until LeoCAD answers after that | 27 / 27 | |
| - select the root and get the summary | 25 / 26 | |
| - `save_project`, 63 MB | 2.7 / 2.2 | |
| - `check_model` | 3.9 / 3.6 | 1464 / 1478 |
| Picture of one of the 40 parts of the house | 0.8 to 1.9 | |
| Picture of the whole park | 51 / 52 | |
| `open_project` of the saved file | 48 / 57 | 2136 / 2127 |
| Until it answers after that | 31 / 36 | |
| `check_model` again | 3.6 / 3.4 | 2284 / 2282 |

- LeoCAD has the same 1,250,000 parts, also after it opened the saved file. The parts of each model are the same and in the same order in both
  files, and so are all 71,527 comments of GlowBricks. Only the order of the models is different.
- `check_model` finds no overlaps and nothing loose. It can only confirm the connections of 25,917 parts, the other 1,224,083 have a stud
  inside or are held by such a part, but are plates without connection data, or on top of them ([not with the connection library](#with-the-connection-library)). A separate script that looked at the file as a grid
  of studs came to the same result: no overlaps, all parts connected to the ground.
- The pictures of single parts of the house look right. The one of the whole park is a dark shape, because the edges cover everything.
  Parts whose color has light edges, like black and brown, are gray in it.
- The time with Qt 6 to open the file is too long, because other programs were running.

### With the connection library

The checks above ran without `shadow.bin`, the LDCad shadow library, next to `library.bin`. LeoCAD then only has a small list of connections and none
for the underside of most plates. The same two parks with it, 2026-12-26, commit f7a97300, same machine, renderer for large projects:

| Qt 5 / Qt 6 | Sydney without it | Sydney with it | Frankfurt without it | Frankfurt with it |
|---|---|---|---|---|
| Parts | 1,250,000 | 1,250,000 | 10,000,000 | 10,000,000 |
| Held | 25,917 | 1,250,000 | 448,089 | 9,988,290 |
| Hold not checked | 1,224,083 | 0 | 9,542,738 | 0 |
| Loose | 0 | 0 | 9,173 | 11,710 |
| Overlaps | 0 | 0 | 0 | 0 |
| `check_model`, seconds | 2.3 / 2.3 | 7.4 / 7.3 | 25 / 25 | 24 / 24 |
| Peak memory of LeoCAD in MB | 1584 / 1604 | 1634 / 1649 | 8100 to 8600 | 9075 / 9162 |

- No part is left whose hold can't be checked. The town of Frankfurt with its 9,988,290 parts and all of Sydney are held, as `grid_check.py` says too.
- The loose parts of Frankfurt are exactly the ones that aren't part of the town: the ships, tram, train, plane and balloon. The ships, tram and train stand on
  tiles without studs. Without the connection library 2,537 of them were "not checked".
- The import takes the same time with it.

### Importing a GlowBricks park

The skyline of Frankfurt of GlowBricks has 10,000,000 bricks: a town in 48 fields and the tops of its towers with 9,988,290, and 11,710 in ships, a tram, a train, a plane and a
balloon. This is how it gets into LeoCAD:

1. Build the park with its own script, `make.sh`, in a work folder. Without the address of a server it doesn't write anywhere else. 85 s, 3.3 GB for Node.js.
2. Write it as LDraw with the exporter of GlowBricks (`dist/engine/ldraw`). One text can have up to 200 million characters, so export each
   build that a scene of the story uses by itself, and append the models that aren't in the file yet. The root model has a line for each of them, first in the file:
   `1 16 20x -8z 20y a b c d e f g h i name.ldr` with the place in studs and plates and the rotation around y. 32 s, 2.8 GB for Node.js. This script isn't in this
   folder because it only works with GlowBricks.
3. `mpd_import.py frankfurt.mpd --save saved.mpd --check --limit 3600`. The longer time limit is needed for the frames of the window.
4. `grid_check.py saved.mpd` as a second opinion, 53 s and 7 GB.

2026-12-26, commit e64b4345, same machine as above, software OpenGL (Mesa under Xvfb). The file has 5,107 models and 479 MB. The largest model has 116 KB of text, so
all of them went through `put_model` and `import_models` wasn't needed. The peak is the one of LeoCAD since it was started. Other programs were running
during a part of the runs, mostly the one with Qt 6, so don't compare the two versions. The import was done again with Qt 6 after `check_model` and the levels of
submodels got their limits: the saved file and the result of the check are the same.

| Seconds, Qt 5 / Qt 6 | A section, 2,000 | A field, 111,341 | Everything, 10,000,000 | Peak memory in MB, everything |
|---|---|---|---|---|
| Import: all `put_model` calls | 0.09 / 0.09 | 2.9 / 2.8 | 245 / 258 | 6504 / 6523 |
| - of these the root, which draws the window | - | 1.0 / 1.0 | 75 / 79 | |
| Until it answers after that | less than 0.1 | 2.3 / 1.9 | 155 / 194 | |
| Select the root and get the summary | 0.03 / 0.03 | 2.2 / 2.3 | 155 / 206 | |
| `save_project` | 0.01 / 0.01 | 0.30 / 0.25 | 26 / 27 | 6504 / 6615 |
| `check_model` | 0.00 / 0.00 | 0.38 / 0.38 | 42 / 60 | 9119 / 9201 |
| `get_snapshot` without edge lines | 0.08 / 0.08 | 2.3 / 2.5 | 155 / 197 | |
| `get_snapshot` with edge lines | 0.14 / 0.14 | 4.6 / 5.1 | 311 / - | |
| New start, `open_project` | 0.17 / 0.16 | 5.1 / 5.9 | 354 / 373 | 8556 / 8622 |
| Until it answers after that | 0.1 / 0.1 | 7.9 / 9.3 | 606 / 590 | |
| `check_model` again | 0.00 / 0.00 | 0.36 / 0.35 | 48 / 40 | 10271 / 10274 |

- LeoCAD has exactly 10,000,000 parts, also after it opened the saved file. The part lines of each model are the same as in the export and in the same order, and so are
  all 389,959 comments of GlowBricks. Only the order of the models is different, and the `0 NOFILE` lines are gone. Qt 5 and Qt 6 save the same bytes.
- `check_model` finds no overlaps. 9,173 parts are loose: the plane, the balloon, and 9 parts of a rowing boat that lies on tiles. It can confirm the
  connections of 448,089 parts, nearly all others have a stud inside but no connection data. [With the connection library](#with-the-connection-library)
  it can check all of them.
- `grid_check.py` finds no overlaps either, and nothing loose in the town. It reports 2,546 parts of the ships, a tram and a train as loose, because they stand on tiles without studs.
  It doesn't check the plane and the balloon, which are between the studs of the town.
- The pictures of the whole park have the right colors and buildings without edge lines, which is what `get_snapshot` does by itself for a model of this size. With them it's a dark shape.
- The window couldn't be used at this size: with software OpenGL one frame took more than a minute, and LeoCAD drew several of them after the project was opened.

The same park with the [renderer for large projects](#after-the-renderer-for-large-projects), 2026-12-26, commit 265b599a. The part of the window and the pictures were measured
again after "Keep the simplified models that other views need", with Qt 6. The window has 800x600 pixels.

| Seconds | Software OpenGL, Qt 5 / Qt 6 | Graphics card, Qt 6 |
|---|---|---|
| Import: all `put_model` calls | 139 / 142 | |
| - of these the root, which draws the window | 0.69 / 0.70 | |
| Until it answers after that | 4.0 / 4.0 | |
| `save_project` | 20 / 22 | |
| `check_model` | 25 / 25 | |
| New start, `open_project` | 61 / 59 | 63 |
| Until it answers after that | 4.0 / 4.0 | 3.4 |
| Frame while the camera turns, the whole park | 0.57 / 0.57 | 0.14 |
| Frame while the camera flies into the town | - / 0.45 to 1.1 | 0.06 to 0.4 |
| First frame of a place that wasn't seen from near before | - / up to 5 | up to 3.6 |
| Click on a building, until its field is selected and drawn | - / 1.8 | 0.56 |
| `edit_model`, add a piece | - / 1.0 | 0.48 |
| `get_snapshot`, 800x600, if most of the geometry is there | - / 1.2 | 0.70 |
| `get_snapshot`, if it isn't there | 6.6 / 9.8 | 6.0 |
| Peak memory in MB | 8376 / 8593 | 6708 |

- A real town takes about 10 times as long as the synthetic projects with the same number of pieces. Those are flat blocks with few visible faces, while the houses have
  windows, roofs and trees, so the simplified geometry of the town is much larger.
- The result of `check_model` is the same as before, and Qt 5 and Qt 6 save the same file.
- The pictures of the park show the colors, houses, windows and trees without studs and lines.
