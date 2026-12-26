# Large models over MCP

`bench.py` measures how LeoCAD handles large models that a client builds through its
[MCP server](../../docs/mcp.md). It needs Python 3, `xvfb-run` and a parts library, and no other
Python packages. If `gdb` is installed it also samples what LeoCAD does in calls that take longer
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
  LeoCAD for a moment, use `--no-samples` for exact times.

"Until it answers after that" is the time until a `ping` is answered right away again, because LeoCAD updates
its window after the call. The largest nested project needs about 9 GB of memory for LeoCAD, and about
1 GB in the work folder.

## Baseline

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

### Bottlenecks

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
5. **Undo of a change that moves many pieces to later steps**: `lcTimelineWidget::Update` searches the list of pieces for each item
   that it moves. With 200,000 pieces this adds 4 s to the time of the frame.
6. **Saving**: `lcFormatValue`, called by `lcPiece::SaveLDraw`, about 2 to 3 µs for each piece.
7. **`get_project` and `list_models` go through all pieces** to find the last step of each model (`lcModel::GetLastStep`), 0.3 s
   with 10 million pieces.

LeoCAD uses about 600 bytes of memory for each piece, and up to 850 while it opens a file.

**Pictures of a whole project with 1 million pieces or more have no colors.** Each piece is smaller than a few
pixels, so the only thing that is left are the lines of its edges, which are nearly as dark as the
background.
