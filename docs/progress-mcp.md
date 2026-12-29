# Progress: MCP server, large models, gap to Stud.io

This file is the log of the work planned in [plan-mcp.md](plan-mcp.md). It gets a new entry after every
step. Newest state first, then the steps in the order they were done.

Numbers are from Linux with Qt 5.15 and Qt 6.10. Unless a step says otherwise, timings use software OpenGL
under a virtual display. Windows, macOS and Qt 5.9 have never been built.

## Where it stands (2026-12-29)

| Part | State |
|---|---|
| Phase 1: MCP server in LeoCAD | done, reviewed, fixed |
| Phase 2: large models over MCP | done, reviewed, fixed; Sydney (1.25 M) and Frankfurt (10 M pieces) imported |
| Renderer for large models | done, reviewed, fixed |
| Phase 3, package A: building aids | done, reviewed, fixed |
| Phase 3, package B: exchange and parts | done as far as it needs no data of Rebrickable (commits 1 to 11 of the design), reviewed, fixed |
| Phase 3, package C: instruction maker | stage 1 (steps) done and reviewed; stage 2 (pages, window, PDF and pictures, MCP tools) done, reviewed, fixed; stage 3 (callouts, movable items) done, reviewed, fixed |
| MCP while dialogs are open | tools that only read work at any time; changing tools work in six kinds of dialogs and name the window that is in the way otherwise; the instructions window can stay open and follows the changes (stages 1 to 3 of the design); large checks, suggested steps and exports of the instructions run while LeoCAD can be used (stage 4). All stages done, reviewed, fixed |
| Phase 3, package D: render and part designer | the old render dialogs and the scene for POV-Ray are repaired, reviewed, fixed; decorating parts: done, reviewed, fixed; a renderer in LeoCAD waits for a decision. Upstream added eyesight-ng as a third program for rendering |
| Upstream | everything up to 51d79654 of 2026-12-29 is merged (steps 19, 20, 23 and 26). Upstream has an MCP server of its own now, see [below](#upstreams-mcp-server-and-ours); a pull request has open points, see step 19 |

Last full test run (fourth merge of upstream, step 26): unit 294 passed; integration 1814 offscreen (197 skipped) and 2009 native (2 skipped); process test 27 of 27; tool scripts 25 of 25; window tests 8 of 8; Qt 5 and Qt 6 alike. The native run had the full
parts library and the sample files; the 2 need the PDF programs and folders for POV-Ray scenes.

### Waiting for the user

- Decide what becomes of the two MCP servers before a pull request, see [Upstream's MCP server and ours](#upstreams-mcp-server-and-ours).
- Choose which of the features under "Left out on purpose" are to be built.
- Decide about a renderer in LeoCAD and a `render` tool for MCP, the rest of package D.
- Open a project with a decorated part in LDView, LPub3D and Studio. By its documentation LDView shows the picture, for the other two nothing is known. None of them is installed here.
- Render one model with a real POV-Ray and one with Blender.
- Try the server once with a real MCP client. Only test scripts and curl have talked to it so far.
- Rebrickable's terms of use have to be read by a person before its data tables are used (full "which sets
  contain this part", "never made in this colour").
- Open one model in Studio and in LeoCAD and compare them. The import was only compared with the small pictures in the
  files, because Studio doesn't run here.
- Upload one exported Wanted List to BrickLink by hand; nothing here proves that BrickLink accepts it.

### Left out on purpose, built only if the user asks (written down 2026-12-27)

The user asked which features these are and which make sense. No effort has been estimated for any of them;
each would get its own design check, code and review. The user has not chosen yet.

Instructions (stage 4 of package C):

| Feature | What it does | Recommendation |
|---|---|---|
| Warning for hidden new pieces | Marks steps where a new piece is behind others and can't be seen, so that the view can be turned; a step further, turn the view by itself | Do it: the main weakness of the pages, and suggested steps produce such cases |
| Arrows | An arrow from the box of a callout to the place of the submodel | Do it: with several outlined places on a page nothing says which one the box means |
| Cover page and text | A first page with a picture of the finished model, and free text on pages | Optional |
| Styles | Fonts, colours, backgrounds, colour of the outline | Mostly not; only a colour for the outline, which is hard to see on brown and orange parts |

The instructions window doesn't block the main window and the tools anymore, this was the fifth one: see step 17.

Weak points of the pages that are in no stage yet: simple pages leave much room empty (several steps on a
page would use it), and a callout that is used in two steps is drawn twice.

Render and parts (later list of package D):

| Feature | Recommendation |
|---|---|
| Keep the prints of Studio when a `.io` file is imported | Makes sense: imported printed parts lose their print today |
| Prints on curved faces | Later |
| Less grain in pictures of the built-in renderer, pictures for a turntable | Only if the user wants the built-in renderer at all |

### Decided by the user

- Encrypted Stud.io `.io` files are opened with the password that the LDraw wiki publishes (2026-12-26).

### Known open points

- Flat projects (all pieces in one model, no submodels) are still drawn piece by piece: 200,000 pieces take
  2.6 s for a frame with software OpenGL.
- The connection library has no data for the undersides of wings 43722 and 43723 (a subpart was renamed in
  the parts library); to be reported upstream.
- Translations are not updated for the new texts.
- Python scripts and upstream's MCP server can add more submodels than LeoCAD opens again, see step 26.
- Reading a large file still blocks the window. Clients get answers to `ping` and `get_project` until all models are read, but not while the project is replaced after that: 8 s for 500,000 parts in one model.
- `suggest_steps` reads the model in one go, 2 s for 200,000 parts, and applying the steps takes 3 to 4 s. Nothing is answered during that time.
- Calls in a JSON-RPC batch still run one after the other and block everything until all are done.
- Rendering was never tried with a real POV-Ray or Blender, nor on Windows and macOS. In the scene for POV-Ray, lights of the model are 25 times too far away, and the default lights make hard shadows.
- The Blender add-on is compared with a checksum from the same address it is downloaded from.
- Decorated parts: one picture for each part, flat faces only, and no stickers as parts of their own. Pictures on parts in Studio files are still not read.
- No tool deletes an ordinary model of the project, only decorated parts.
- Opening a file with 10,000 different parts takes 19 to 60 s, because the list of all parts to load is searched again for each of them.
- Instructions: no arrows or cover page, and new pieces behind others can't be seen. The orange outline is hard to see on brown and orange parts.
- Suggested steps: tall thin parts stand early, and nothing checks if new pieces can be seen. The window shows no picture of a step before it's applied.
- Removing step 1 can leave two key frames at step 1 for a piece, camera or light. It was like that before, and a test pins it.
- A model whose submodels have hundreds of thousands of pieces close together doesn't show all of them. The limit was only measured with software OpenGL.
- The instruction text of `get_snapshot` in large projects: far sections are simplified; `detail: "exact"`
  gives the complete picture.

## Upstream's MCP server and ours

Since 51d79654 upstream has an MCP server of its own, which it calls an experimental trial. Both are in this fork, and the user will decide later what becomes of them. This section compares them and doesn't recommend one.

**Everything about upstream's server is by reading, it was not built here**, because pybind11 is missing: `common/python/mcp.py`, `qt/lc_mcp.cpp`, `docs/python-mcp.md` and `tests/python_mcp.py`. Where it says *tried*, a test program without Python made the same
calls into LeoCAD as the bindings, without a window. What is said about ours is from [mcp.md](mcp.md) and the tests.

| | Upstream's | Ours |
|---|---|---|
| Start | `leocad --mcp`, alone: not with a project, a script or an export | `--mcp-http`, `--mcp-stdio` or the preference, also with a project |
| Build | only with `CONFIG+=python`: Python 3.13 and pybind11, which are off by default | every build, no new dependency |
| Code | about 630 lines of Python and 155 of C++, on top of the bindings | 27 C++ files in `common` |
| Document | one in the background, no window. The user sees nothing until the file is saved | the project that is open in the window. The user sees each change, can go on by hand, and shares undo with the client |
| Display | needs OpenGL, so maybe a virtual display | the same, and opens a window. Forwarding to another LeoCAD needs no display |
| Transport | standard input and output | standard input and output, and HTTP on 127.0.0.1. Several clients can use one window |
| Protocol | always answers 2025-11-25, no matter what the client asked for | 2025-06-18, 2025-03-26 or 2024-11-05, the one that the client asked for if possible |
| Tools | 35, made from the signatures and texts of the Python bindings when it starts, so they are never different from the reference | 35, written by hand, with instructions for the client, hints which ones change something, and structured results |
| Objects | references such as `Piece:3f...`, valid until the object is gone | ids of pieces, names of models |
| Results | JSON as text, one picture | text and structured JSON, pictures |
| Several changes | up to 1,000 pieces in `add_pieces`, or the same properties for 1,000 objects. All or nothing | up to 100 different operations in `edit_model`, each for up to 10,000 pieces, whole models as LDraw text or from a file. All or nothing |
| Undo | recorded, but there is no tool for it | `undo` and `redo` |
| Axes | those of LeoCAD: **z up**, rotations as x, y, z in degrees or matrices, translation in the last row | those of LDraw files: **y down**, a brick on the ground has y = -24, rotations as matrices |
| Colors | LDraw codes of the palette | LDraw codes, names, and RGB values |
| Long calls | one after the other, no answer to `ping` meanwhile, can't be canceled | large checks, exports and suggested steps run while other tools are answered, and can be canceled |

**Only upstream's has**: reading and writing each property of pieces, cameras, lights and models, for one object, a list or a page of a collection; adding, changing and removing cameras and lights; framing a camera, and pictures through it; a picture of a
single part, turned and in a color; the step that hides a piece; selecting cameras and lights; renaming, duplicating and removing models; filters for printed parts, stickers and aliases in the search.
**Only its bindings have**, not its tools: which connectors fit together and where (`Connection.get_matings`). `get_part` returns the connectors.

**Only ours has**: building instructions (steps, pages, callouts, PDF and pictures), `suggest_steps`, inserting and removing steps; `check_model` for overlapping and loose parts; `attach` and `list_connectors`; mirroring, groups; decorating parts; BrickLink Studio files, Wanted Lists
and `find_sets`; export to other formats; LDraw text in and out; `import_models`, summaries and simplified pictures for models with millions of parts; the view of the user, questions and dialogs, copies of unsaved work.

### Limits and safety

| | Upstream's | Ours |
|---|---|---|
| Size of a request | 1 MiB | 4 MiB |
| Pictures | up to 2048x2048 | up to 2048x2048 |
| Lists | 200 parts, 1,000 objects | have limits for each tool |
| Submodels | no limit in the bindings, see below | 250 levels, 500,000 submodels |
| Who can connect | only the program that started it, so it needs no token | with HTTP every program of the computer if there is no token, `--mcp-stdio` always has one |
| Files that a client can name | a single `.ldr` or `.mpd` name in the folder where LeoCAD was started | each path that the user can use, of the types that a tool accepts |

**The workspace of upstream's server is a check of names, not a sandbox.** It's the folder where LeoCAD was started. No option sets it, and nothing checks that it's meant for this, so a client that is configured without a folder can give it the home folder.
`File_open`, `File_save` and `File_save_as` refuse folders, absolute paths, links and other extensions. `File_save_as` never replaces a file. These are the only arguments with a path, `path` was taken out of the tools for pictures, which use a temporary folder in the workspace. What is still possible:

- **Overwrite each `.ldr` and `.mpd` file in this folder**: `File_open`, then a change, then `File_save`. There is no question and no copy. It can also make any number of new files.
- **Read models outside of it.** LeoCAD loads the files that a model refers to, also with `../`. The documentation says so, and that only trusted models should be opened. But a client can make such a model itself: it adds a model with the name `../other/car.ldr`, which LeoCAD accepts, places it, removes it, saves the file and opens it again.
  *Tried*: LeoCAD then loads that file. No tool returns its text, but the client can see its shape in pictures and get its size. It has to know the name, and only `.ldr`, `.mpd` and `.dat` files can be read this way.
  Our tools refuse names with folders for this reason.
- **Keep it busy or use up the memory**: 40 models that each use the one before twice are 2^40 parts. *Tried*: the list of parts takes 0.1 s for 2^22 and twice as long for each level more. Nothing can stop it but ending the process.
- *Not possible, as far as the code shows*: running code (a request is only read as JSON, tools and properties come from a fixed list, and Python doesn't look for modules in the workspace), files with other extensions, writing outside of the folder, and the network.

With ours a client can read and write files anywhere, within the types of the tools, which upstream's doesn't allow. It's meant for clients that the user trusts, see [mcp.md](mcp.md#security).

### What a merge of the two could look like

1. **Leave both as they are.** Costs little now. There are two names, two sets of tools with different axes for the same things, and two places for each new feature and each fix. In a pull request the maintainer gets a second server next to his own.
2. **One server, with the tools of both.** Our transports, sessions, cancellation and window stay, and upstream's generated tools are added in builds with Python: `lcMcpToolProvider` is our interface for tools. Clients then see up to 70 tools, with two kinds of axes and two ways to name a piece, unless one side is changed.
   References have to survive changes by the user, one rule for files is needed, and Python would run in the window while a user works. A medium amount of work, and it can only be tested with a Python build.
3. **Upstream's server as the only one.** What only ours has becomes Python bindings, one small pull request after the other, and the tools are generated from them. Most of that code doesn't depend on MCP: checking, mirroring, connections, instructions, Studio files, large models. This fits the design of the maintainer best.
   The most work: bindings, texts and tests for each feature. The live window, HTTP, several clients and canceling have to be added to his server or are lost, and so is MCP in builds without Python.

## Steps

### 1. MCP server (phase 1) — 2026-12-25

Commit b6a3162d. LeoCAD serves MCP itself: `--mcp` (HTTP on 127.0.0.1, port 3845) and `--mcp-stdio`; off by
default. 23 tools to read and edit the open model, files, snapshots and exports. One `edit_model` call is
all or none and one undo step.

- Review by three reviewers, 26 findings fixed, re-check, second round of 9 fixes. Among them: a crash on
  steps above 2^31, reading files through part references, a token file for `--mcp-stdio` that a second
  instance verifies with a challenge.
- Direct colours are saved as the standard `0x2RRGGBB`. LeoCAD up to 26.09 does not read that form on piece
  lines.
- Tests at the end: unit 236; integration 619 offscreen, 628 native; process 22 of 22.

### 2. Benchmark and faster piece list (phase 2, items 1 and 1a) — 2026-12-26

Commits 5a3a5ce5 to 7813835e. Reviewed: no defects.

- `tools/mcp/bench.py` measures import, save, open, snapshot and edits at 100,000, 1 million and 10 million
  pieces.
- The pieces of a model moved from `lcModel` into `lcPieceList` (tests first, then the move, then the
  change). Insertion uses a binary search, pieces are found by id through a map.
- A flat model of 200,000 pieces opens in 7.4 s instead of 90 s.
- Three bugs found by the new order tests and fixed: a hide step before the show step, more than 10,000
  steps in the timeline, a hide step lowered by removing a later step.

### 3. Import, check and generator (phase 2, items 2 to 4) — 2026-12-26

Commits 713cdf14 to e6a360b5, review fixes 969cad19 to 5bdcc083 and 385ae612.

- New tools `import_models` and `check_model` (overlapping and loose parts); `tools/mcp/mpd_import.py`,
  `tools/mcp/voxels2mpd.py`, `tools/mcp/grid_check.py`.
- The search for connected pieces moved into classes of its own (`lcConnectionGraph`, `lcBoxGrid`,
  `lcModelCheck`).
- Review found two crashes and a hang (no limits in `check_model`, deep chains of models, a partial
  import); fixed: 15 million parts and 5 minutes at most for a check, 250 levels of submodels at most, an
  import changes nothing if it fails, scripts start LeoCAD with a random token.
- Sydney: 1,250,000 pieces in over MCP in 30 s, saved, reopened, both Qt versions, part lines identical to
  the export.

### 4. Frankfurt, 10,000,000 pieces — 2026-12-26

Commits e64b4345, 60eaf980. The park of GlowBricks went in through the MCP interface with both Qt versions:
5,107 models, 245 to 258 s for the import, 479 MB saved, the same count after a fresh start; all 10,005,106
part lines identical to the export; one field read back by GlowBricks without loss; 0 overlaps.
`get_snapshot` leaves out edge lines for large models, which gives pictures in colour.

Not met at that point: the window could not show the model (over a minute for a frame). See step 5.

### 5. Renderer for large models — 2026-12-26

Commits 2fd92e4c to 3dd12a98, review fixes 5b00a90b to 722192ec. Described in
[large-models.md](large-models.md).

- Picture tests for small models first. Then: each model remembers its size and a simplified geometry
  (`lcModelProxy`); in projects with 50,000 pieces or more, submodels outside the view are skipped and far
  ones are one mesh. Smaller projects, exports, instructions and printing are drawn as before.
- Frankfurt, 10 million pieces: 0.57 s for a frame of the whole park (0.14 s on the graphics card of the
  processor), LeoCAD answers 4 s after opening it (was about 10 minutes), adding a piece takes 1 s (was
  over 80 s).
- Review: no old picture after 17 kinds of edits; small models unchanged. Fixed after it: the test that
  should find old pictures could not; `get_snapshot` got `detail: "exact"`; translucent pieces of
  simplified submodels are drawn one by one; OpenGL ES 2 without 32 bit indices uses the old way.

### 6. Connection library — 2026-12-26

Commits f7a97300, c1a62e2c, 20f25965. The file `shadow.bin` was missing on the development machine, so
`check_model` could not confirm the hold of most plates. With it: Sydney 1,250,000 of 1,250,000 held;
Frankfurt 9,988,290 held and 11,710 loose, which are exactly its vehicles. LeoCAD and `check_model` now say
when the file is missing.

### 7. Package A: mirror and problems in the window — 2026-12-26

Commits 15e83f60 to 4a20769e, review fixes 0bfa1b69 to a5a8577c, 4729cd45, 72d041f9. Described in
[building-aids.md](building-aids.md).

- **Mirror** (Piece > Mirror, and op `mirror` of `edit_model`): handed parts are replaced by their twin,
  symmetric parts are turned, no part gets a mirrored matrix; a submodel that is not symmetric gets a
  mirrored copy. Of 23,496 parts about 14,000 are their own mirror image and about 1,400 have a twin; parts
  without a mirror image are placed upright and listed.
- **Problems** (View menu, off at first): overlapping parts red, loose parts orange, a count in the status
  bar and a panel that selects them. The check runs in the background; not by itself above 500,000 parts.
- Review found a crash when mirroring nested submodels and three more defects in the mirror; all fixed.

### 8. Package A: connections — 2026-12-26

Commits 817c0747 to 849bedcf, review fixes 052cd35a to 7c5e1253.

- MCP tools `list_connectors` and `attach`: a client connects pieces by their connectors (studs, pins,
  axles, clips, hinges, balls) instead of calculating coordinates. Tried on 32 pairs of real parts and on a
  crane of 17 pieces built through MCP only.
- Window: "Pivot Point to Connection"; new hinges and balls snap to the other half under the mouse. Of
  76,400 pinned mouse places, only places that connected nothing before have changed.
- Bugs fixed on the way: a part on a pin that is already in another part; the axes of a turned pivot.
- Review fixes: `attach` says which pieces lose their connection and can move them along; submodels land
  on top; a hinge turned past its stop is refused; `check_model` finds pieces that are turned into each
  other at a joint.

### 9. Package B: exchange with BrickLink — 2026-12-26

Commits e45d8720 to a3eb2cf1 (Wanted List) and "Find the sets that contain a part". Described in [exchange.md](exchange.md).

- **Export of a Wanted List**: the file had no tests and was wrong for most printed parts. It now uses the BrickLink
  numbers in the keywords of the parts library (11,184 parts have one). Compared for the whole library, 11,289 of
  24,735 parts get another number, 9,258 of them printed parts and stickers. Single stickers become their sheet.
- **Colors**: 148 of 324 have a BrickLink number, the others are written without one and are reported now. Before, five
  of them had negative numbers, such as -1. No number was added from memory.
- **Check**: missing parts, parts drawn in the project, single halves of a part, unknown numbers and colors, with the
  pieces that have them. In the window it's a dialog before the export with *Select Pieces*, over MCP
  `get_parts_list {check: true}` and `export {format: "bricklink"}`. `car.ldr` and `pyramid.ldr` of the library have no
  problems, so ordinary models aren't nagged about.
- Not checked: if a part was ever made in a color. That needs the data of Rebrickable.
- Unverified: nobody has uploaded a list yet, so it isn't known which numbers BrickLink accepts.
- **Find Sets with This Part** (Piece menu, context menus, MCP `find_sets`): works without network from the notes in the
  parts library. 12,803 of 24,735 parts have some, 9,816 of them printed parts and stickers. Ordinary bricks have none,
  and the window and the tool say so instead of answering "no sets". The full answer needs the data of Rebrickable.
- **ZIP reader** (a1154981, 1c35bbc3): the number and sizes of files in an archive were used without a check, so a small
  file could end LeoCAD or ask for 4 GB of memory; fixed, with limits. It also reads the traditional encryption now.
- **Files of BrickLink Studio** (File > Import, File > Open, `open_project`, `import_models`; from 62d79db5): `.io` files
  open with their parts, colors, submodels, steps and custom parts. What was left out or replaced is listed.
  Encrypted files open with the password of the LDraw wiki.
- Tried on 15 files from the internet, 13 saved by Studio 1.0 to 2.26 and 8 of them encrypted: all open. Of 98,840
  parts, 1 stays a placeholder (its file wasn't written by Studio and has no shape for it). Of the others that the
  parts library doesn't know by their name or that came with the file, 3 different ones were found by their BrickLink number, 1 got
  the shape from the file and 2 are custom parts. The largest file has 95,549 parts: 0.8 s to open, 1.06 GB of memory.
  The files are not in the repository because of their licences.
- The same files have a copy of the model with the numbers of BrickLink, which gave an independent check of the Wanted
  List: of 327 different parts 299 have the number that Studio uses (272 before this step), and all colors but one. That
  one, Medium Tan, was added (22878962). Most of the others are parts that Studio divides in another way, or older
  numbers in older files.
- **Review fixes** (8885181a to 970c46e5): `.io` files of a few KB can't use up the memory anymore, also in the window; all limits and the worst case (5.3 GB) are in [exchange.md](exchange.md).
  Models keep different names (Cyrillic, upper and lower case) and empty ones stay, names with folders are changed. `find_sets` leaves out values that are no set numbers (17 since 9c19d932, 33 before) and has pages. Two printed legs with one number are one
  part. 9 numbers of the BrickLink table are corrected: 324 of 343 parts are the same as in Studio (315 before, each spelling of a part counted). A tab for each model of `add_model` needed 15 MB, now the last 10 stay open.
  Found, not changed: names of models are compared in Latin-1 in the whole program, and which of the numbers `6192`, `2536`, `3957a`, `4093a` and `700a` BrickLink uses isn't clear from the samples.

### 10. Package C: steps — 2026-12-26

Design in `build/designC/package-c.md`. How steps are saved is described in [building-steps.md](building-steps.md).

Bugs first, each with tests that failed before:

- **Empty steps** (58b626b3): a model that got fewer steps kept the `0 STEP` lines of the file. The sample with 42 steps was
  saved with 33 empty ones after changing it to 10.
- **Hidden cameras** (d6944eee) were lost on saving because of a missing space. Files that have it are read now.
- **`ROTSTEP`** ends a step like `STEP`. **Files with this line show more steps than before.** The line stays at the end of its step,
  and its rotation isn't used: there was no way to check the meaning of the angles.

**Automatic steps** (a77b9ca8 and "Suggest the building steps of a model"): *Piece > Suggest Steps...* shows a first draft before it changes anything, over MCP it's
`suggest_steps`. One undo step.

- Compared with the steps of the authors, for the files that have some (limit 8 pieces, only models with 5 pieces or more). "Same order" is the share of pairs of pieces from different steps that come in the same
  order, "same steps" how well the groups match (F1), "below" are pieces that go below or into something that is already there, "held by nothing" the ones in the air.

| File, pieces | Steps: author, LeoCAD | Same order | Same steps | Below: author, LeoCAD | Held by nothing: author, LeoCAD |
|---|---|---|---|---|---|
| 03, 205 | 4, 37 | 0.72 | 0.10 | 6, 6 | 5, 7 |
| 05, 471 | 85, 91 | 0.84 | 0.52 | 45, 10 | 11, 5 |
| 06, 28 | 13, 5 | 0.99 | 0.58 | 0, 0 | 0, 0 |
| 07, 221 | 11, 49 | (9 pieces) | (9 pieces) | 1, 34 | 0, 0 |
| 09, 148 | 13, 23 | 0.77 | 0.40 | 18, 15 | 1, 0 |
| 11, 224 | 25, 36 | 0.67 (41 pieces) | 0.34 | 15, 0 | 1, 0 |
| 12, 612 | 106, 114 | 0.88 | 0.31 | 59, 58 | 46, 9 |
| 15, 116 | 43, 18 | 0.65 | 0.38 | 23, 0 | 0, 0 |

- For the five files of the design (05, 06, 09, 12, 15) 84 pieces go below something, the prototype had 97. 37 of the 84 hang on the piece above, so there is hardly another way. The others are avoidable in part.
- Looked at six steps in a row of three models: a person could build them. Weak: tall thin parts and tools stand early and are in the way, and some steps add pieces that can't be seen from the front.
- Size: walls of 98,000 bricks 3 s, 196,000 bricks 13 s, 196,000 bricks in random places 37 s. 1 million pieces in one model needed more than 2 minutes, so more than 200,000 are refused. The file with 95,549 parts has them in
  submodels, 0.1 s for the largest one with 4,651 pieces.
- **Review fixes** (after the table was made, it has the new numbers of 15): 20,000 bricks in one place needed 6.5 GB and 150 s. The time is checked everywhere now, the lists have limits, and the new timings with bad shapes are in
  [building-steps.md](building-steps.md). A rotation stays with its step, and suggested steps report how many are removed. Parts with data for their studs only, such as the wing 43722, are held by the pieces below them.

- **Review fixes: rotation steps, set numbers, last step, HTML index.**
  - **Rotation steps** (d9dbd5b2): the `ROTSTEP` line follows the pieces of its step when they get another step number. Before, it ended the step of other pieces or was lost. The window, `edit_model`, `insert_step` and
    `remove_step` say how many are removed. The rule is in [building-steps.md](building-steps.md#steps-in-files). A test does 3,000 random changes of 100 files. Files without this line are saved as before: c95512d0
    compares 6,000 of them with the code of the earlier versions.
  - **Set numbers** (9c19d932): names in capital letters (`BL19003`) and old sets with one or two digits are listed. 5602 of the 5619 values of the library are, 5586 before.
  - **Last step** (75ca4925): files that end with `0 STEP` opened "at step 2 of 1". They open at the last step with pieces now.
  - **HTML export**: the links in the index had another order each time, now it's the one of the project.

**Data for the instructions** (the last two commits of this step): a view, a page break or "hidden" for each step, and the page setup, are saved as `0 !LEOCAD INSTRUCTIONS` lines, see
[building-steps.md](building-steps.md#instruction-data-in-files). They move along when steps are inserted or removed, and all of it can be undone. A file without such data is saved as before. **Nothing sets or
shows them yet**, that's stage 2.

### 11. Package C: pages and export — 2026-12-27

**Before the new pages.** Tests for the old pages, their printing and the pictures of the parts lists came first (b5346296), then the changes that keep the behaviour: pictures of parts lists have their own file
(81755c53, same pictures as before in both Qt versions), so has the order of the steps (c2f0e61e), and the options of a picture are one structure instead of the preferences (d5763208).

Bugs, each with a test that failed before:

- **Order of the pages** (2b06e5dc): several new submodels in one step came in the order of their addresses in memory, another one each time.
- **Pixels where two pieces touch** (45ff36b8) had another color after opening a project again, because meshes were sorted by address too.
- **Data for steps that aren't there** (review, "Limit the data of the instructions"): a million lines used 270 MB and slowed down each edit. Only steps up to 10,000 can have data now, undo steps share it, and data after the
  last step is kept for undo but not saved.
- **Mirrored copies of submodels** (review) lost the data. They have it now, with mirrored views. The other ways to copy a model already kept it.
- **Lines of later versions** were dropped on saving. They are kept now, up to 1000 for each model.

**The new pages.** Layout, pages, one renderer for the window, printing, PDF and PNG, and the new window ("Replace the pages, the printing and the window of the instructions"), then the MCP tools `get_instructions`,
`get_instructions_page`, `edit_instructions` and `export_instructions`. For users: [instructions.md](instructions.md).

- **Printing is different now**: all steps of a page and the parts lists are printed, with 300 dpi instead of the resolution of the screen, on the paper size of the instructions. Before, only the first step of each page was
  printed, without parts. The HTML export and the export of images are as before.
- **The window is new**: pages on the left, the page in the middle, settings on the right. The font and color settings of the old one are gone, they were never saved. It was modal, so the MCP tools said that it had to be closed, until step 17.
- The old pages cut off large models at the top and bottom. Now the camera fits the model in each step, and new pieces have an orange outline.
- Found by using it: canceling the print preview crashed, Qt can't show a preview without pages. Test and fix are in the same commit, the code wasn't released.
- Pieces of very large models were black on the pages, the edge lines covered them. The lines are thinner now, and left out if they are still too wide. The test failed before.
- Tried with samples 05 (91 pages), 12 (112) and 15 (22 after `suggest_steps`) in the window and over MCP, and with sample 13 (95,549 parts, 121 pages, 1.0 GB, 0.2 s for a page on the screen).

Export as PDF with 300 dpi, OpenGL in software, while other tests were running on the computer:

| Model | Pages | Time | File | Peak memory |
|---|---|---|---|---|
| sample 05 | 91 | 23 s | 14.7 MB | 717 MB |
| 4,990 bricks in 499 steps | 500, in five ranges | 497 s | 244 MB | 1.36 GB |

`export_instructions` stops after 5 minutes and leaves no file. A page needs longer the more pieces the model has at that step, about 1.5 s with 4,000. So long instructions have to be exported in ranges of pages over MCP;
the window has no limit, and shows the progress.

### 12. Package D: render repair — 2026-12-27

The first part of package D, for the render dialogs that were there already. Nothing is decided yet about a renderer in LeoCAD, a `render` tool for MCP and the part designer. **Neither POV-Ray nor Blender is installed on this
computer**, so no picture was rendered: a script that remembers its arguments took their place, and the scenes were checked as text.

- **Blender is started without a shell**: names and paths from the opened file ended up in a shell script and in Python code. Now LeoCAD starts Blender itself, with code that is always the same, and passes the values as JSON.
  The test of the Blender program in the settings and the installation of the add-on on Windows are done the same way. All other places where LeoCAD starts a program were checked, they had no shell.
- **Folder of Blender**: two names for one folder (`Blender` and `blender`) kept Blender from working on Linux. Then the first render crashed if the settings had never been opened.
- **Results**: an old picture is not shown as the new one anymore. The dialog asks before it replaces a file, and the file only changes when the picture is complete.
- **Missing programs**: the dialog says what it looked for and how to set it up.
- **"Open in Blender"** waited forever if Blender wrote nothing.
- **Scene for POV-Ray**: the floor was a wall far away and is now under the model. Two of the four default lights were below the model. The camera angle was too wide in wide pictures. Pictures on parts are written now, as PNG files
  next to the scene (`car-texture-1.png`); `export` over MCP lists them and refuses to replace one without `overwrite`.
- `Project::ExportPOVRay` (740 lines) is now the class `lcPOVRayExporter`, with the same scenes for nine models before and after. Its tests came first.
- Tried in the window with the script: both renderers, cancel, a file that exists, nothing installed, and a name full of special characters.

Tests on de27b4a1: unit 258; integration 1217 offscreen (104 skipped) and 1319 native (2 skipped); process test 22 of 22; tool scripts 22 of 22; Qt 5 and Qt 6 alike. `SaveDialogSuffix` still hangs now and then: the project of an earlier
test is still watched, and the question about its changed file opens on top of the file dialog.

**Not tried**: Windows and macOS, the download of the add-on, and all of it with the real programs.

### 13. Package C: callouts — 2026-12-27

**Findings of the review of stage 2**, each with a test that failed before:

- `%1` in the name that the user chose for exported pictures was replaced. ("Keep placeholders in the names of exported pictures")
- `put_model` and `import_models` ignored instruction lines above the limits and didn't say so. ("Report instruction lines that are ignored in imported models")
- **An export went on after SIGTERM.** It stops at the next page now and leaves no files, and the copy for the recovery is saved: ended after 0.2 to 2.2 s with a PDF and with pictures of 500 pages. A hidden folder that is left if LeoCAD is
  killed at once is removed by the next export after a day. ("Stop an export of the instructions when LeoCAD is asked to end")
- The window could be used in the first half second of an export. ("Block the instructions window from the start of an export")
- `2× door` didn't count that the house with the doors is built three times. It's `6× door` now. ("Count submodels in submodels that are built several times")

Before the callouts, the pages were changed to be made in one pass ("Make the pages of the instructions in one pass"), because a step has to be on its page before it's known if its callouts fit. The pages of samples 05, 11, 12 and 15 have the
same pixels as before.

**Callouts.** A submodel with up to 6 steps can be a box next to the step that uses it, set in the window or with `edit_instructions`. The rules are in [instructions.md](instructions.md#callouts).

- The box is where it leaves the model largest. At first it was only tried with the normal size of its pictures, and step 7 of *Upper Section* in sample 05 got a model of half the size it has now.
- What doesn't fit has pages of its own as before, with a reason in the window and in the answers of the tools.
- Renamed and mirrored submodels stay callouts. If one is deleted, a message says which callouts are removed.
- Sample 05 has 72 pages instead of 91 with four of its submodels as callouts.

**Movable items.** The picture, the number, the parts list and the callouts of a step can be dragged in the window or placed with `move_item`, and reset.

- Nothing makes room for an item. It can't leave the page, and the window and the tools say what overlaps.
- One drag is one undo step. The places are parts of the room for the step, so they survive another page size.
- A file with callouts and places was opened and saved with stage 2, Qt 5 and Qt 6: no byte was different.

**Tried** over MCP only: a house with 98 pieces and four equal windows, steps suggested, the window as a callout, exported as a PDF with 11 pages. It can be built from the pages. What is still poor: most pages have a lot of empty room, the
last page has one row of parts, nothing shows where pieces behind others go, and no arrow points from the box to its place. In the window with sample 05: a callout set, moved, reset and undone.

### 14. Package D: decorate parts — 2026-12-27

Before parts can get pictures of their own, some things that were there already had to be repaired. The tests for them failed before, unless it says something else.

- `SaveDialogSuffix` doesn't hang anymore: the test programs stop watching the files of finished tests. ("Stop watching files of finished tests")
- **A model could put any file that LeoCAD can read into the scene for POV-Ray**, with a name such as `/etc/hostname` in `HEADER_INCLUDE_FILE`. Only plain names of files in the include folders of POV-Ray and LGEO are used now, other ones
  give a warning when the file is opened and stay in the file. *Who used a path there* has to copy the file to the `include` folder of POV-Ray and to write only its name. ("Include only files of the POV-Ray folders in scenes")
- The model for Blender was written to the projects folder, over a file with the same name, and was never removed. It's in a temporary folder now. ("Write the model for Blender to a temporary folder")
- **Pictures in opened files had no limits**, so a file of some kilobytes could use the whole memory. Now there are: PNG and JPEG only, 8 MiB, 8192 pixels on a side, 32 megapixels, and 256 megapixels for all pictures of a file. Damaged pictures,
  wrong sizes and 10,000 tiny pictures were tried. The 138 pictures of the parts library look the same as before. ("Read pictures of models with limits")
- **Parts that are drawn in the project were missing in the parts lists.** They were only in the list of a single step, with their file name. Now they are in `get_parts_list`, the parts of the model properties, the CSV and HTML files and the
  pictures of parts, marked as custom parts. The check for BrickLink still says that they can't be ordered. ("List parts that are drawn in the project")
- Models that were changed and saved lost their options for POV-Ray, such as the floor. They are saved now. ("Save the options for POV-Ray with the model")

**The faces of parts.** A picture can be put on flat faces that can be seen from outside. Curved faces, faces with studs, rims and faces inside of a part are refused. The prototype offered a hidden plane inside of the curved slope 15068, the test
if a face can be seen fixed that. 4,500 random parts of the library took 25 ms each on average and 2.3 s for the slowest one, with no crash. ("Find the faces of parts for pictures")

**The new part** is a file in the project with the lines of the original one, `!TEXMAP` lines for the face and the picture as `!DATA`. The line `0 !LEOCAD PART BASE 3068b.dat` names the original part: from there LeoCAD takes the connections, and
the parts lists say *custom print of 3068b.dat*. Names of other files, of the part itself and of unknown parts are ignored there. The surface of the new part was compared with the original one triangle by triangle, and saved files are the same
after they are opened and saved again. ("Make decorated parts")

**Over MCP**: `list_part_faces` and `decorate_part`, see [mcp.md](mcp.md#decorating-parts) and [decorate.md](decorate.md). `put_model` accepts texture lines only if their picture is in the project already.

- Tried from start to end with MCP only: signs on a tile, a slope, three sides of 1 x 4 bricks and a torso. In the snapshots they are the right way up, not mirrored and inside of the face, and transparent areas have the color of the part. The
  picture after saving and opening is identical, pages of the instructions and their pictures of parts have the prints, and the scene for POV-Ray uses them. A test checks the direction of four colors on seven faces.
- `get_parts_list` with `check` reports the parts as custom parts and names the plain ones.

**In the window**: *Piece > Decorate Part...* with a preview. It was tried with the script on a tile and a torso: choosing the picture, turning and moving it, other faces, applying, undo and redo.

Tests on a6ec33fa with the window: unit 278; integration 1408 offscreen (121 skipped) and 1527 native (2 skipped); process test 22 of 22; tool scripts 22 of 22; Qt 5 and Qt 6 alike.

**Not tried**: other programs that open these files, Windows and macOS.

**Review fixes** (2026-12-28). The tests failed before, unless it says something else.

- **Descriptions like `FILE evil.ldr` or `!DATA x.png` made an empty model**, and `!LEOCAD PART BASE 3001.dat` replaced the base part. They are refused, and a new part is read back and compared before it's added.
- **A file of 4 MB with 10,000 parts and pictures needed 5.5 GB** and wasn't opened. It needs 0.5 GB now. A file can have 4096 pictures; the largest files within the limits needed up to 2.9 GB. Refused pictures are in the warnings when a file is
  opened. If a file still needs too much memory, it's refused and the project that was open stays, but not always: with 60,000 parts and little memory left, 8 of 12 tries ended like this and 4 with a crash in the settings class of Qt. There is no
  test for it.
- **After 64 tries with `decorate_part` all further pictures were refused.** New parts that no piece uses are not saved and not counted now, and `remove` removes a part. The rules are in [decorate.md](decorate.md#parts-that-are-not-used).
- CSV parts lists: names with commas added columns, and names like `=1+1` were formulas. They get an apostrophe in front. Tooltips of parts showed names as HTML. The HTML files were right already.
- Mirroring reports decorated parts in `print_not_mirrored`.
- `import_models` leaves out pictures that aren't in the project with a warning, as the manual said. It refused the whole file.
- **A model could show a picture from any folder**, such as `../secret/x.png`, and `get_snapshot` returned it. Only plain names in the folder of the file, `textures` and `parts/textures` are used now. *Who has models with other folders* gets a warning that
  says what to move. Pictures in the file come before files with the same name.
- Photos of phones are the right way up, and pictures with more than 384 KiB are made smaller. A pipe with the name of a picture blocked the window. Names of Windows devices such as `nul` are refused, which was *not tried* on Windows.

Tests on 912c9bb0 (after the merge of upstream) with these fixes: unit 291; integration 1633 offscreen (169 skipped) and 1800 native (2 skipped); process test 26 of 26; tool scripts 23 of 23; Qt 5 and Qt 6 alike.

### 15. Review fixes — 2026-12-27

Findings of a review of the steps, the instructions and the exports. The tests failed before, unless it says something else.

- **Adding a piece after opening a file that ends with `0 STEP`** put it into the last step. It gets a step of its own again, as in the LeoCAD that this is based on. Only the number of steps that the tools report is different: it includes the
  empty step at the end, so there is no "step 2 of 1" anymore. ("Begin with the empty step after the last one of a file again")
- **Suggested steps removed callouts, places and views without a word.** Everything that belongs to a step of the old numbering is still removed, but the window and the tool say what before it's done. The page setup and lines of later versions
  that belong to the model stay, and so do such lines of a step if there is still one with that number.
- **POV-Ray scenes**: *File > Export* asks before it replaces pictures, a scene that can't be written leaves the old pictures alone, and the scenes `a b` and `a_b` don't share pictures anymore. A very long model name doesn't damage the scene.
- Instruction lines that make no sense give a warning when a file is opened or imported.
- Moved items stay 5 mm away from the edges of the paper and above the number of the page.
- If LeoCAD was killed while it replaced pictures, the next export to the same folder brings the old ones back, or says where they are.
- The temporary folder of *Open in Blender* is removed when Blender ends, or when LeoCAD exits after that.
- A picture that couldn't be moved back after a failed export was deleted with the temporary folder. It stays there now, and the next export takes care of it.
- The process tests waited too short for a message on standard error, which failed now and then. It never failed in 30 runs here, but always with a delay that was added on purpose.
- On Windows, names like `a.exe:b.bat` are refused, and only an existing `.exe` file is started as administrator. *Not tried*, there is no Windows here.
- The numbers of sets in the parts library were checked again: 21,352 mentions of 5,592 numbers, and 20 mentions of 10 names with letters, such as `BAM2019` or `comcon023-1`. No number of a minifigure or a book is among them, so nothing had to change.

### 16. MCP: fewer refusals — 2026-12-28

The user asked to remove everything that stops the tools, such as modal dialogs. The design has four stages, see [plan-mcp.md](plan-mcp.md). For users: [mcp.md](mcp.md#while-you-use-leocad).

**Stage 1: reading at any time, and errors that help.**

- **All tools that only read work while a dialog, a menu, a drag or an edit is open**, `get_snapshot` and `get_instructions_page` too. For this, 36 dialogs were opened in a test, with all 16 reading calls in each of them. Only one tool runs at a time.
- **Tools that change something say what is in the way**: the title of the dialog, or the text of a question, and what the user has to do. `get_project` has a `state` with the same information.
- **A field in the properties that only has the focus doesn't stop the tools.** Before, one click into *X* stopped them until the user clicked somewhere else. A number that was typed and isn't finished still does.
- **A scroll bar or a list that is held for more than 10 s** was taken for a mouse button that was released somewhere else. Over a window of LeoCAD the limit is 60 s now. Drags in a view had no limit before and have none now.
- **"File Changed" and the question about recovered work are not modal anymore.** The project is marked as changed at once, *No* is the default, and the question closes itself after saving or opening another file. `save_project`
  doesn't replace the changed file without `overwrite`. The recovery question had stopped all tools after a crash until somebody answered it.
- **A proxy that was started while LeoCAD was busy** answered with the same error forever. It tries again now.

Bugs, each with a test that failed before:

- The minifig wizard crashed without a parts library.
- After Return in a field of the properties, what was typed next in the same field was an edit without an undo step of its own.

**Stage 3: changing tools in dialogs that don't depend on the project.** *About*, *Check for Updates*, *Find Sets*, *Preferences*, the three windows of *Render* and the check for BrickLink stay modal for the user, but the tools can change the project
behind them, or open another one. Dialogs that one of these opens count too, for example the choice of a color in the preferences.

- **The check for BrickLink** kept a list of pieces. It checks the model again before *Export Anyway* and *Select Pieces* do something, and shows the new list if it is another one.
- **Find Sets** can be opened by the menu of a view, which a tool can delete with the project. The dialog doesn't make the menu wait anymore.
- **Render** uses the scene that was written at the start. A test changes the project while a script takes the place of POV-Ray.
- The user can undo what a tool did only after closing the dialog. `get_project` says so.

**Stress test.** `McpStress` mixes random actions of the user (dialogs, menus, dragging in the view, typing in a field, commands) with random calls, and compares the state after each accepted action with a second window where only these are repeated.
24,000 steps without pictures and 3,000 with them, with 1,601 dialogs: no crash, no difference, and everything could be undone and redone. All errors that it found were in the test itself.

Tests on 20574e18: unit 279; integration 1481 offscreen (147 skipped) and 1626 native (2 skipped); process test 22 of 22; tool scripts 22 of 22; Qt 5 and Qt 6 alike.

**Tried in the window**: fields, menus, a scroll bar held for 15 s, the file written by another program, and new projects behind *Preferences*.

Found here, and fixed in step 18:

- Turning the wheel over the panel with the properties changes the number under the mouse, and the tools have to wait until the user leaves the field. This is not new.
- Text that isn't finished in fields for steps and names is replaced if a tool changes the model.
- A long export or check stops the window (stage 4).
- The process test starts LeoCAD with its default settings, so it asks the server of LeoCAD for updates.

**Not tried**: Windows and macOS. There, dialogs of the system for files and colors have an event loop of their own. If such a dialog isn't known to Qt as a modal window, changing tools aren't stopped by it.

### 17. MCP: the instructions window stays open — 2026-12-28

Stage 2 of the design. For users: [instructions.md](instructions.md#the-window).

**What it does now**

- **All tools work while the window is open.** It shows changes of the tools and of the main window a moment later, and *Follow Changes* goes to the page that was changed, but not until 5 seconds after the user did something in the
  window.
- **The step is found again by its pieces** if steps are added or removed before it. A number that the user is typing and a view that is being turned stay with this step. If the step is gone, they are dropped with a message.
- **Undo in the window** only takes back its own changes, and only if nothing else was changed in the same model after that. The button says what it undoes, or why it can't.
- **Another project** is shown in the same window. Without the new code, and with a window that isn't modal, the test for this crashed, because the pages point to the models of the old project.
- **During an export or while printing** the tools that change something have to wait. The error names the page and for how long it is running. Closing the window cancels the export first and leaves no file.

**How**: `lcProjectNotifier` has signals for changes of models, projects and preferences. The models don't know who uses them. ("Tell other windows about changes of the models")

Bugs of the old window, each with a test that failed before:

- **Turning the model with the mouse ended when the page was drawn again**, so it only turned until the first pause, and the view wasn't saved. ("Turn the model with the mouse until the button is released")
- A click or a number that came within 0.6 s after a turn of the mouse wheel was lost. ("Keep a click that follows a turn of the mouse wheel in the instructions window")

Time from the call of `edit_model` until the page is drawn, with OpenGL in software while two other test runs used the computer, so all of them are upper limits:

| Model | Pages | Early step | Middle | Last |
|---|---|---|---|---|
| sample 05 | 91 | 0.3 s | 0.4 s | 0.6 s |
| sample 12 | 112 | 0.5 s | 0.8 s | 0.6 s |
| 5,000 bricks in 500 steps | 502 | 0.2 s | 0.5 s | 4 to 6 s |

The layout of 502 pages needs 0.02 to 0.04 s of it. The last step has all 5,000 bricks, there it took 3.8 to 5.9 s in several runs, with up to 1.4 s for the picture of the page alone; what the rest is wasn't examined. While nothing
changes, LeoCAD uses 0.1 to 0.3 % of one core, the same as without the window.

**Random test**: `InstructionsWindowStress` mixes the window, the mouse, exports and the tools. After a quiet moment the page has to be the same as in a new window, and at the end the saved file has to be the same as after the same changes
without the window. It ran for 6,000 steps without pictures and 6,000 with them, for each of Qt 5 and Qt 6, and for 2,500 with AddressSanitizer. It found the drag that ended.

Tests on 10b2ff5b, before it was rebased onto 1a2c02ca: unit 279; integration 1545 offscreen (151 skipped) and 1694 native (2 skipped); process test 22 of 22; tool scripts 22 of 22; Qt 5 and Qt 6 alike. After that, only the unit tests, the tests of the
window and the tools, the process test and the scripts ran again, with Qt 6.

**Not tried**: Windows and macOS. There, nobody has seen yet if the window stays above the main window, and if Cmd-Z and Cmd-W go to the right window on macOS. Tools that change something are still refused while a mouse button is held,
also in this window.

### 18. MCP: long tools — 2026-12-28

Stage 4 of the design: a tool that takes long doesn't stop the window and the other clients anymore. For users: [mcp.md](mcp.md#while-a-tool-is-running).

- **`check_model` and `suggest_steps`** copy what they need from the model and work in another thread. If the user changes the model or one of its submodels meanwhile, the tool ends with an error that says so. `suggest_steps` applies the steps
  in one go as one undo step, or not at all.
- **`export_instructions`** draws one page after the other and lets everything else run in between. The pictures of a page set all that they need from OpenGL themselves, so snapshots, pages and the window can be drawn in between. The files
  are byte for byte the same as before, apart from the dates and ids in a PDF. Any change of the project ends it without a file, and it waits while something is dragged.
- **`open_project` and `import_models`** look at their connections while they read, and stop if the client is gone. The project from before stays open then. The window waits for them as before.
- **Meanwhile** all tools that only read work, from every client. Changing tools and a second long tool wait for half a second and then name the tool that is running. `get_project` has it in `state`, with the seconds and the progress.
- **Cancel**: a tool ends with its client. `notifications/cancelled`, a closed connection, a deleted session, the end of standard input, quitting LeoCAD, and a *Cancel* button in the status bar stop it, and nothing is left half done.
- **Left out**, as the design says: progress notifications, asking for the result of a tool later, and a thread of its own for the server.

Measured with Qt 6 while other tests were using the whole computer. The first number is the longest time that `get_project` needed for an answer while the tool was running, the second one the time from closing the connection until LeoCAD was free:

| Tool | Whole time | Longest answer | Cancel |
|---|---|---|---|
| `check_model`, 1.2 million parts | 2.9 s | 0.09 s | 0.01 s |
| `check_model`, 9.6 million parts | 17.9 s | 0.6 s, reading the model | 0.04 s |
| `suggest_steps`, 200,000 parts in one model | 7.9 s | 2.0 s, reading the model; 3.5 s for applying | 0.08 s |
| `open_project`, 1 million parts in 100 models | 8.2 s | 1.1 s while reading, 2.7 s for replacing the project | 0.11 s |
| `open_project`, 500,000 parts in one model | 12.3 s | 0.8 s while reading, 8.4 s for replacing the project | 0.13 s |
| `import_models`, 1 million parts | 23.2 s | 0.6 s | 0.86 s |
| `export_instructions`, 500 pages with up to 500 bricks | 101 to 238 s, depending on the other work of the computer | usually below 0.5 s, one page; the slowest ones 1.5 s | 0.1 s |

Drawing page by page costs next to nothing: 287 s of processor time for the PDF, 283 s in one go. The limit of 5 minutes counts only the time for drawing now. LeoCAD exits 0.3 s after SIGTERM during an export, 2.7 s once, without a file.

Small things from the list of step 16:

- The wheel over the properties scrolls them, and only changes a field that has the focus.
- Text that isn't finished in the fields for steps and names stops changing tools, like numbers do.
- The tests and the tool scripts start LeoCAD with `LEOCAD_NO_UPDATE_CHECK=1`, so they don't contact any server. A process test looks at the connections of LeoCAD while it starts.

Bugs, each with a test that failed before:

- Connections that the client had closed counted for the limit of connections while a tool was running.
- The first version of these tools used the thread pool of Qt. Qt 5 also needs that one to convert large pictures, so on a computer with one core the window would have waited for the tool. They have their own threads now. *View > Highlight Problems* (the check in
  the window) still uses the pool of Qt.
- During an export an answer took several pages if the window needed time to draw itself, 2 s in the example above.
- LeoCAD waited up to 4 s for a check when it was closed on a busy computer, because the check didn't look if it was canceled while it prepared the parts. It's 0.3 s now.

**Stress test**: `McpStress` starts long tools and cancels them between the actions of the user now. 16,000 steps without pictures and 6,400 with them on Qt 6, and 12,000 without them on Qt 5, with more than 1,400 long tools, over 900 of them stopped: no crash, no difference and no file that was left. It found the problem with the thread pool on Qt 5; the other errors were in the test itself.

**Threads**: the tests of `check_model` and `suggest_steps` and the stress test ran with ThreadSanitizer (Qt 6, only LeoCAD is built with it, and a small library tells it where Qt hands a task to a thread and back). No report is left about data
of LeoCAD that a check or the suggestion of steps uses. The other ones are about how Qt hands over its own objects, and about the loader of parts, which hasn't changed.

Tests on de6a7add, before it was rebased onto 6beb3a92: unit 290; integration 1577 offscreen (166 skipped) and 1741 native (2 skipped); process test 26 of 26; tool scripts 23 of 23; Qt 5 and Qt 6 alike. After that, only the unit tests, the tests
of the tools, the steps and the instructions, the process test and the scripts ran again, with Qt 6.

**Not tried**: Windows and macOS, and a real MCP client that cancels.

### 19. Merged upstream master (26.12) — 2026-12-29

47 commits of leozide/leocad, 991a5cc8..5e13ac2f, as a merge commit (2abe5d0e). New from upstream: *File > Render > Eyesight-ng Render*, *Open in Blender* as a button in the window of Blender, step images that don't change the model,
errors instead of lost data when a file is opened or saved, moving pieces inside a submodel, undo branch points.

**Where upstream's code replaced ours**: step images (`lcRenderTarget`, no temporary step anymore), the window for rendering with its temporary folder and the start of Blender, the state of piece assets, `NOFILE` lines, cameras and colors
of POV-Ray scenes. **Kept from ours in upstream's code**: a render asks before it replaces a file and only replaces it with a complete picture, says what is missing for Blender, and *Open in Blender* writes to a temporary folder and not next to
the projects of the user. The options of pictures, simplified models, tinted problems and decorated parts go through upstream's classes.

**What is different for the tools**

- A model that isn't open in the window has a current step of its own, and pictures never show pieces that are hidden or in a later step.
- Two models with the same name, or models that contain each other, are errors when a file is opened or imported. Before, one was left out with a warning. `get_ldraw` ends each model with `0 NOFILE`.
- A project that is saved to another folder no longer writes the old one into the file, and such lines are ignored. So a file of somebody else can't name a folder for its pictures, but the pictures have to be copied along.
- Upstream has no new question that could stop a tool. The settings of eyesight-ng are a dialog, but belong to the window for rendering, which doesn't stop the tools.

**Rendering all cameras** (new in upstream) wrote the scene for each camera when the last picture was done. The tools can change the model meanwhile, so it stops with a message then. The test failed before.

**eyesight-ng** gets its files and settings as separate arguments without a shell, with fixed file names in a temporary folder. Tests start all three renderers with hostile names of models, cameras and files; nothing had to be changed for that.
Upstream replaced an existing picture without a question if only one camera is rendered. Ours asks.

Tests on e94fac36, Qt 5 and Qt 6 alike: unit 291; integration 1630 offscreen (169 skipped) and 1797 native (2 skipped); process test 26 of 26; tool scripts 23 of 23. All tests that pass in upstream's own master (unit 19, integration 513 native,
Qt 6) pass here too. Before the merge, on aec943bc: unit 279; integration 1533 offscreen (148 skipped) and 1679 native (2 skipped); process test 22 of 22; tool scripts 22 of 22.

**Tried in the window** with the full library: bricks, steps, saving and opening over MCP, pictures, the three windows for rendering, the settings of eyesight-ng, and the instructions.

#### Upstream bugs found

For reports to upstream. All of them are fixed in this fork.

| Bug | Where in upstream | How to reproduce | Fixed here in |
|---|---|---|---|
| **Commands in the name of a model are run by a shell.** The name went into a shell script and into Python code. | `lcRenderDialog::RenderBlender()` and `OpenInBlender`, `qt/lc_renderdialog.cpp`, up to 26.09. 26.12 starts Blender without a shell. | Set up Blender, open an MPD file that starts with `0 FILE a$(touch hacked).ldr`, *File > Render > Blender* | 39665cea |
| **The test of Blender still uses a shell script with a fixed name** in the temporary folder, `blender_test.sh`, which another user of the computer can prepare. The path of Blender is in the script, a `$(...)` in it is run. | `lcBlenderPreferences::ConfigureBlenderAddon()`, `common/lc_blenderpreferences.cpp`, also in 8ec31cbe | Create `$TMPDIR/blender_test.sh` as another user, or as a link to a file, then choose the Blender program in the settings of the renderer | 39665cea |
| **A render with one camera replaces an existing picture without a question.** Only *All Cameras* asks. | `lcRenderDialog::RenderButtonClicked()` (`RenderCount > 1`), `ShowResult()`, `qt/lc_renderdialog.cpp`, 26.12, POV-Ray and eyesight-ng, and Blender if its setting to overwrite is on | Type the name of an existing picture into *Output* and press *Render* | 2abe5d0e |
| **Open in Blender replaces a file of the user.** The model is written to `<projects folder>/<model>_Blender.ldr` and stays there. | `lcRenderDialog::RenderBlender(nullptr)`, `qt/lc_renderdialog.cpp`, 26.12 | Save a file `car_Blender.ldr` in the projects folder, open `car.ldr`, *File > Render > Blender > Open in Blender* | 2abe5d0e |
| **The pictures of *All Cameras* can show different models**, if the model is changed while the first one is rendered. The window is modal, so upstream only has this if something else changes the model, such as a script. | `lcRenderDialog::StartRenderCamera()`, `qt/lc_renderdialog.cpp`, 26.12 | See the test `RenderCamerasModelChanges` | e0508f5f |
| **A model can show pictures of any folder.** | `lcPiecesLibrary::FindProjectTextureFile()`, `common/lc_library.cpp`, 26.12 | `0 !TEXMAP START PLANAR ... ../other/photo.png` in a model | 6beb3a92 |

`lc_meshloader.cpp:865` gives a warning with `-Wshadow` (`FinalSections`). This is upstream's code and harmless, so it stays.

Open before a pull request:

- Upstream's rules (`common/AGENTS.md`) want an approval for each change of the file format: the `0 !LEOCAD INSTRUCTIONS` lines, `0 !LEOCAD PART BASE` for decorated parts, and direct colors in the lines of pieces.
- They also ask for small commits, no default arguments for new parameters, few `auto`. Our code doesn't always follow that.
- `docs/plan-mcp.md`, this file, `.mcp.json` and the benchmark results in `tools/mcp` are notes of the fork.
- *Not tried*: a real eyesight-ng, POV-Ray and Blender. Scripts take their places in the tests.

### 20. Merged upstream master again (Python, edit history) — 2026-12-29

48 more commits, 5e13ac2f..8ec31cbe, as a second merge commit (c5815614). New from upstream: a Python console and scripts (only if LeoCAD is built with it), one history for all edits, checks against models that contain each other, projects
that are owned by the application, and more choices if the file of a project was changed by another program.

**Python**

- It's **off by default**: only `qmake CONFIG+=python` builds it, which needs a prepared Python 3.13 and pybind11 (`tools/python/prepare_python.py` downloads them). Our builds have none of it, and need nothing new.
- It's a panel (*View > Toolbars > Python Console*) for the user, not a dialog. Scripts are run by typing into it, with *Run Python Script* in its menu, or with `--script file.py` on the command line. They can do everything that the user can do.
- **Nothing else runs code**, checked in the source: no tool of MCP, no argument of one, no file that is opened and nothing in a project gets to the interpreter. It doesn't read the settings of Python on the computer, and doesn't look for
  modules in the folder of the project. There is no tool for it, on purpose.
- `--script` is refused together with `--mcp-stdio`, because the client can't answer the dialogs of a script.
- *Not tried*: a build with Python, because its parts aren't on this computer. The files that don't need pybind11 were compiled with the option. The files in `common/python` are upstream's without a change.

**Where upstream's code replaced ours**: the history (`BeginEdit`, `EndEdit`, `CancelEdit` instead of our history sequences), loading and saving a project (`lcApplication::LoadAndSetProject`, `SaveProjectAs`), renaming and removing models, the
check for models that contain each other. **Kept from ours**: the fast list of pieces, the limit of 250 levels, loading with a progress that can be stopped, Studio files, notifications about changes, and questions that don't block.

**What is different**

- **Undo and redo fail, and change nothing, if a submodel can't come back** because the project was changed in between: the model would contain itself or have more than 250 levels. Before, these pieces were left out with a warning. The steps before
  that one can only be undone after the other model was changed. The tools return the error, *Undo* and *Redo* in LeoCAD show it.
- If the file was changed by another program and there are unsaved changes, the question has the choices *Reload*, *Keep Editing* and *Save As*. Upstream asks with a dialog that blocks the window, which would stop the tools. Ours doesn't block.
- A selection and an edit are one step now if they belong together. One call of a tool is still one undo step.

**Found by the tests after the merge**: pages of models that are much wider than deep were cut off, because upstream limits the angle of cameras now. Fixed in 25a2ea82. `PlacementInsertGrid` expects slightly
other numbers now (3 of 2,400 places), because upstream rounds the matrix of a camera differently.

Tests on be863973, Qt 5 and Qt 6 alike: unit 291; integration 1644 offscreen (171 skipped) and 1813 native (2 skipped); process test 26 of 26; tool scripts 23 of 23. With c5815614 only `PagesShowAllOfTheModel` failed.

**Tried in the window** with the full library: adding bricks and a submodel, a call that fails, undo and redo, a file that another program changed while there were unsaved edits (more edits over MCP, then *Reload*), a redo that is refused, over
MCP and with the button, a Studio file with suggested steps, and the window for the instructions.

**Not tried**: Windows and macOS, and upstream's own tests without our changes for this version.

### 21. Review 14 and its fixes — 2026-12-29

A review of the state after both merges of upstream (0a0b6649). It compared LeoCAD before and after the merges with the same files and calls, and tried harmful files, large files, pictures, exports and undo.
**It found no defect that the merges introduced.** What it found was there before, or comes from a stricter rule of upstream that our own code didn't follow yet.

| Found | Fixed in |
|---|---|
| A file of 2 KB can have a million bricks, or 2^40, by using each submodel twice. Opening it took minutes and up to all of the memory, and went on after the client was gone. | "Limit the submodels that a small file can make" |
| Files with many colors (40,000 took 28 s) or many drawn parts (40,000 took 20 s) opened in quadratic time. | "Open files with many colors faster", "Load many parts at once without looking at all requests each time" |
| Upstream refuses files that would lose pieces, but `import_models`, `put_model`, `mpd_import.py` and the import of Studio files still left the pieces out. LeoCAD could also save files that it refuses. | "Refuse the same files in all tools and never save one of them" |
| `textures/x.png` wasn't found anymore, links to pictures outside of the project were followed, and nothing said that a picture is missing. | "Find pictures in folders of the project, but don't follow links out of it" |
| Pictures were left out of POV-Ray scenes without a word. | "Name the pictures that are missing in POV-Ray scenes" |
| CSV files had no commas in the names of parts. | "Keep commas in the descriptions of CSV files" |
| The active model after `open_project` depended on the tabs of the user. | "Show the main model after open_project" |
| `get_project` said "unsaved changes" without an edit if another program had changed the file. | "Say why a project without edits counts as changed" |

**What is different for users**

- A model can have 500,000 submodels, counted with all copies, and exports with each part accept 15 million parts. Parks with 400,000 pieces in sections aren't affected.
- Studio files and imports with two models of exactly the same name, or with a part outside of a model, are an error now. They were opened without these pieces before.
- A description that begins with `FILE`, `NOFILE` or `!DATA` is saved as `0 // FILE ...`, and spaces around the name of a model are removed.
- Pictures in folders below the project are found again. Links that lead out of it aren't followed anymore.

Also fixed: the test `ProjectWatcherSwitch` failed in about 1 of 75 runs since b5d2b247, because it didn't wait for the answer to a question.

**Stays as upstream does it**: duplicate names, submodels that contain themselves, lines that aren't complete, and colors such as `#FF00FF`, `0x2ZZ` or `1e3` are errors when a file is opened. They were warnings before the merge. The error has the line now.
A model that a mirrored copy made stays after undo, the result of the tool says so.

**Checked, nothing found**

- *An instance that didn't end after SIGTERM*: this is Qt 6, not LeoCAD. It paints windows with several threads and waits for them, also if they couldn't be started because there is no memory left ("Thread creation error" on standard error).
  The window doesn't react after that, not to a signal either. It happens each time with 2.6 GB of address space (`ulimit -v`), `QSemaphore::acquire()` in `QRasterPaintEngine::drawLines()`. The process has to be killed then, see the limits in [mcp.md](mcp.md#limits).
  With enough memory, 2,400 of 2,400 instances ended (200 for Qt 5 and Qt 6 each: idle, while it starts, with a client connected, with the instructions window open, after `check_model` with 10,000 parts, after an `open_project` that failed).
  It took 0.3 s, but up to 8 s while the disk was busy with other builds: LeoCAD saves its settings about 12 times at the end, and Qt waits for the disk each time. LeoCAD can't start with the offscreen platform, so this was only tried with X11.
- *The end of the process in the graphics driver* (llvmpipe) after "not enough memory": the project that was open is the same after the error, and no part of the new one is kept. The new tests also pass with AddressSanitizer.
- The 15 Studio files that we try, and a model of `voxels2mpd.py`, can be saved, opened again and imported with the same number of parts.

| Measured (Qt 6, software OpenGL) | Before | After |
|---|---|---|
| 20 models, each uses the next one twice | 150 s, 2.6 GB | refused at once |
| 16 models, the same way | 17 s | 8 s, nearly all of it drawing |
| 20,000 / 40,000 / 80,000 colors | 4.7 / 28 / 166 s | 1.4 / 2.0 / 3.1 s |
| 10,000 / 20,000 / 40,000 drawn parts | 1.1 / 4.6 / 19.8 s | 0.6 / 1.1 / 2.9 s |
| 400,000 pieces in sections, open | 2.3 s | 2.2 s |

Tests on e0799983, Qt 5 and Qt 6 alike: unit 293; integration 1757 offscreen (185 skipped) and 1940 native (2 skipped); process test 26 of 26; tool scripts 25 of 25.

**Not tried**: Windows and macOS. The names of devices, drives and streams are refused by their form, which was only tested on Linux.

### 22. Review 13 and its fixes — 2026-12-29

A review of the server while dialogs are open and while tools take long, on 0a0b6649, with the running program: calls from several clients during long tools, tools canceled at many points, requests that are broken or closed, all questions
and file dialogs, the instructions window and exports, undo and redo, standard input, and the stress test.

**What held**: reading tools get answers during all long tools, a canceled tool leaves nothing half done, an export gives the same file while clients read, one call is one undo step or changes nothing, `edit_model` is all or nothing, and requests
without the token are refused. The stress runs found nothing.

**Found and fixed**, the first three with tests that failed before:

- **LeoCAD crashed after *Save As...* in the question about a changed file** (b5d2b247). The file dialog opened while the message box was still handling the click on its button. Native file dialogs (tried with the one of GTK) have an event
  loop that Qt doesn't count, so Qt deleted the closed box in it, and used it after the file dialog. This happened with each *Save As...*, also while nothing else was going on, but it only crashed if something else had taken the memory.
  With AddressSanitizer filling freed memory it crashed every time. The two questions that don't block, about a changed file and the project of the last session, use the same function, and their answers come after the box is gone now.
  (The commit message also names results of a check. That's wrong: these are ordinary warnings that block, and don't have the problem.) The instructions window, the problems, the part sets and the *Cancel* button of the status bar were
  checked by reading and don't have it.
- **40 connections that didn't send anything kept all clients out for 30 seconds** (3f1156e8). A connection has 5 seconds to send headers with the token now, and the oldest one without it is closed if there is no room. With 40 idle connections
  `ping` needs less than 0.01 s. What remains is in [mcp.md](mcp.md#security).
- **After undo of `suggest_steps` with `apply` the model still had the number of steps from before** (a051ff39), because the current step stayed at the last one of them. The same for inserted steps and for pieces in a new step. An edit remembers
  the current step now.
- **The text about calls while a tool is running was wrong** (204411ba): only calls in the first half second of the running tool wait. The behaviour stays, the text and the instructions for clients are right now. They also say from when on
  `suggest_steps` can't be canceled, and that `notifications/cancelled` needs the session id. This corrects step 18.

What the answers do while a tool is running: *Save As...* doesn't end an export, only the name of the file changes. *Reload* ends the tool with an error. `suggest_steps` with `apply` changes nothing if it is done while the file dialog is open.
The test `McpQuestionAnswers` has the combinations: the question about a changed file with and without unsaved changes and the one about the last session, each button, Escape and closing the window, while nothing else happens, during an export, during `suggest_steps`, with the project replaced before and after the answer, and twice.

**The time for the last page of a large model** (step 17, 4 to 6 s with 5,000 bricks) consists of these parts: the main window is drawn before `edit_model` replies (0.4 to 0.9 s), then the page (0.5 s, up to 1.4 s on a busy computer), and if the page was drawn
less than 3 s ago, the window waits up to 3 times as long as that took, at most 3 s, on purpose: this leaves the computer to the one who makes the changes. A single change took 1.0 s until the page was there, and 1.7 to 2.4 s
while the computer was busy; a second one 1.2 s later took 3.8 s. More than that wasn't seen again, so the pause is the likely reason for the 4 to 6 s. The small pictures at the left need another 0.4 s each. Nothing was changed.

The reviewer's scripts for the questions ran 20 times each with Qt 5 and with Qt 6, and 10 times each with Qt 6 and AddressSanitizer, without a fault.

Tests on 204411ba (before a rebase that only changed documentation), Qt 5 and Qt 6 alike: unit 293 passed; integration 1757 offscreen (185 skipped) and 1940 native (2 skipped); process test 26 of 26; tool scripts 25 of 25.

Three older tests looked at the result of a question right after the click, which was too early now and then after b5d2b247. e0799983 and 7a660d1a let them wait. With a delay of 50 ms before each answer, all tests pass.

**Found and not changed**: while a native file dialog is open, SIGTERM doesn't end LeoCAD until the dialog is closed (GTK, waited 12 s). It was like this before.

**Not tried**: Windows and macOS, whose native file dialogs also have their own event loop.

### 23. Third merge of upstream master (Python: colors, model images, parts library) — 2026-12-29

2 more commits, 8ec31cbe..72b5bc56, as a merge commit (7f6b5115). New from upstream, only for scripts in a LeoCAD that is built with Python: `get_colors()`, `Model.save_image()`, `search_parts()` and `get_part()`. For all builds: pictures of
steps that are saved in a folder with `%1` or similar in its name get the right file names (*Save Image*, HTML).

**Conflicts**: two, `common/lc_model.cpp` and `common/lc_model.h`, both about step images. `PrepareStepImage` and `SaveStepImages` have upstream's new parameters for the camera, `RenderStepImage` keeps our options for pictures.

**Checked**

- The new functions only use what our fork still has. `save_image` always draws all details, never simplified models. `search_parts` and `get_part` of Python have their own search in the list of parts. They don't use the keywords or BrickLink numbers that our fork reads.
- Nothing new gets to the interpreter: the new functions are only called by scripts, and give back names, descriptions and colors as data. The console, its menu and `--script` are still the only ways in, and no tool of MCP uses them.
- The files that depend on `CONFIG+=python` but not on pybind11 compile with the option, and so does a file with the same calls into LeoCAD as the new functions, with Qt 5 and Qt 6.

Tests on 4ad15d65, Qt 5 and Qt 6 alike, the same as before the merge: unit 293; integration 1757 offscreen (185 skipped) and 1940 native (2 skipped); process test 26 of 26; tool scripts 25 of 25.

**Not tried**: a build with Python and upstream's tests for it (`tests/python_bindings.py`), because pybind11 isn't on this computer.

### 24. Review 15 and its fixes — 2026-12-29

A re-check of the program after steps 21 to 23, on 37b15ab6: files with many submodels, dialogs and signals, descriptions, broken lines, pictures and connections.

**Found and fixed**, each with a test that failed before unless it says otherwise:

- **A file of 3 to 9 KB kept LeoCAD busy for minutes** (19540196) if all of its 245,000 to 500,000 submodels are in the same place. Everything but the drawing was fast. The window was drawn once inside of `open_project`, because a view is drawn when it gets its size, and once
  before the answer was sent, with up to 1.5 million draw calls. The 4 GB were the queue of llvmpipe, which keeps everything until it's drawn. The simplified models for large projects were in use, but they only help if a model is small in the picture or outside of it.
  Now there is a limit for what a picture costs, see [large-models.md](large-models.md#many-pieces-in-the-same-place). Exact copies in the same place are left out first, which looks the same. Resizing doesn't draw, the answer is sent before the next picture, and `open_project` doesn't replace the project
  of the user if its client is gone.

  | Qt 6, software OpenGL | open before | after | snapshot before | after | memory before | after |
  |---|---|---|---|---|---|---|
  | 3 levels of 79 (499,359 submodels) | 141 s | 0.2 s | 71 s | 0.1 s | 4.1 GB | 0.4 GB |
  | 4 levels of 22 (245,410) | 62 s | 0.1 s | 35 s | 0.1 s | 4.1 GB | 0.4 GB |
  | 3 levels of 79, all next to each other | more than 100 s | 0.2 s | - | 0.4 s | - | 0.8 GB |
  | park with 9,998,736 parts | 50 s | 48 s | 0.8 s | 0.8 s | 6.2 GB | 6.2 GB |

  The park doesn't reach the limit, so it's drawn as before. The first call after opening it takes 2 s longer (4.7 s for a summary), because the first picture of the window is drawn then and not before the answer; both calls together need the same time. The worst file that was found, 22^4 copies of a part with 20,000 faces, opens in 0.1 s, and each frame of the window takes 8 s. A click into the 79^3 model takes 1.7 s.
- **SIGTERM, SIGINT and SIGHUP didn't end LeoCAD while a dialog of the system was open** (d682483d). After the copy is saved, dialogs are closed as with *Cancel*. If one doesn't close, LeoCAD ends after 5 s without it, or after 30 s during an export of the instructions. This is the point that step 22 left open.
- **Descriptions that begin like a command were lost** (30c35941), such as `Name: x` or `!LEOCAD MODEL ...`. They are saved as `0 // Name: x` now, like the ones with `FILE` since step 21, wherever they come from. `put_model` refuses `0 FILE` without a name, and warns if the name is another one.
- **A piece with 12 numbers was read as the part "dat" by `open_project`** (58348d61), and refused by `import_models`. All tools use the same function now, and errors name the line in the file.
- **No warning for pictures with names of more than 255 characters** (94b29195).
- **Without a token, idle connections could keep others out for 5 minutes** (e930a4cd). They are closed after 5 seconds, or sooner if there is no room.
- **The folder `textures` can be a link again** (97d6da0f), links in it that lead out of it are still refused. [decorate.md](decorate.md#pictures-in-other-files) says what this protects against.
- **Undo that would make too many submodels names the one that has grown** (35dac963).
- The recovery question in a program without `--mcp` was tested with late answers (54b0c6e5). It worked, nothing was changed.

`tests/mcp_window_test.py` is new. It starts LeoCAD with an X server of its own, for all of this that needs a real window.

**Different for users**

- A file with a piece line that has a number missing, or letters directly after a number, can't be opened anymore. Before, it got a wrong part.
- Models with some hundred thousand submodels close to each other don't show all of them, `get_snapshot` with `detail: "exact"` fails for them, and so does an image or an export of pictures above a higher limit.
- Descriptions with these words have a `//` in the file. Older versions and other programs show it.
- Clients of a server without a token have to connect again after 5 seconds without a request. HTTP clients do this by themselves.

**Decided**: if the client closes standard input while a dialog is open or there are changes, the window still stays, as documented. A signal ends it then.

Each commit had the whole test run before it was pushed. Tests on 54b0c6e5, Qt 5 and Qt 6 alike: unit 294; integration 1808 offscreen (190 skipped) and 1996 native (2 skipped); process test 26 of 26; tool scripts 25 of 25; window tests 6 of 6.
In the complete run one of the window tests failed with Qt 5, because it didn't look for a dialog as small as that one. The test was corrected, and the window tests ran again with both versions; the C++ code is the same.

**Not tried**: a graphics card. The costs were measured with software OpenGL, a card needs less for each pixel, so the limit is on the safe side, but what its driver does with memory isn't known. Windows and macOS, whose file dialogs have their own event loop too, and on Windows Ctrl+C.

### 25. Review 16 and its fixes — 2026-12-29

A review of 19540196, the limit for what a picture costs. It found no way around the limit, but pictures that were wrong because of it. `lcSceneLimiter` was moved out of `lcScene` before anything was changed (8ec54df6).

**Found and fixed**, each with a test that failed before unless it says otherwise:

- **Pieces far away from each other were left out as copies** (9d0b443c), because the rotation was rounded to 1/16. A wheel of 360 spokes next to a nest of submodels was drawn with 120 of them, and a grid with a hub got gaps. Copies are now only left out if all corners of their boxes are
  within half a pixel. If that isn't enough, the largest pieces in the picture are drawn first. See the table in [large-models.md](large-models.md#many-pieces-in-the-same-place).
- More is drawn because of this if submodels overlap a little, and llvmpipe kept up to 2.9 GB for it. LeoCAD now waits after each 5,000 draw calls, which needs 0.4 GB and about a tenth more time (in the same commit; the window test for this file failed before).
- **Nobody was told that pieces are missing** (7b80ef5a). The status bar has their number now, and `get_snapshot` says what is different in this picture, and not what could be. This is new, so there was nothing to fail before.
- **20,000 parts with many studs in one place directly in the edited model blocked the window for 23 s** (ddfbcb8e) with a file of 740 KB, and a snapshot took up to two minutes. The limit only counted submodels. The pieces of the edited model count as well now, except that their number alone doesn't matter in a view.
- **A click tested the faces of every copy** (7d9c59d3), which took seconds with 493,039 bricks and minutes with 234,256 baseplates.
- **Images failed with "Error creating images."** (13507bfc) if there are too many pieces for one with all details. The message has the reason now. **Pages of the instructions could miss pieces without a word**, which nobody had noticed, because these pictures are simplified like a view. They are complete or fail now.

| Qt 6, software OpenGL | before | after |
|---|---|---|
| Spokes of the wheel with a nest in a snapshot, 360 are in the file | 120 | 360 |
| 20,000 `3811.dat` in one place, one frame | 23 s | 0.02 to 0.09 s |
| the same, snapshot of 1280x1024 | 128 to 153 s | 0.1 s |
| the same with 20,000 colors, one frame | more than 20 s | 2 to 3 s, at the last levels |
| 3 levels of 79 bricks (493,039), snapshot | 0.1 s | 0.1 s |
| the same, slowest answer during clicks | 3.3 to 5.0 s | 1.2 s, for the preview of the submodel |
| 4 levels of 22 `3811.dat` (234,256), slowest answer during clicks | minutes | 0.15 s |
| 3 levels of 79 next to each other, one frame and snapshot of 320x240 | 0.4 s and 0.4 s, with holes | 2.4 s and 5.3 s, 5,972 pieces missing, which is said |
| park with 9,998,736 parts, open and first snapshot, memory | 48 s and 5.4 s, 6.9 GB | 48 s and 4.6 s, 7.0 GB |

The pictures of the 15 sample files, a park with 400,000 parts, the one with 9,998,736, a flat model with 20,000 pieces and one with many copies below the limit are the same as before, pixel by pixel. The text of `get_snapshot` is different, because it doesn't say anymore that something may be left out.

**What can still take long**: a frame or a snapshot at the limit, 3 to 7 s with software OpenGL; `detail: "exact"` below its limit, up to a minute; a page of the instructions that has to be made again with all details, the same; an exported image, up to 10 minutes at its limit.
Selecting a submodel draws it in the preview as well, which has a limit of its own.

Each commit had the whole test run before it was pushed. Tests on 13507bfc, Qt 5 and Qt 6 alike: unit 294; integration 1811 offscreen (197 skipped) and 2006 native (2 skipped); process test 26 of 26; tool scripts 25 of 25; window tests 8 of 8.
`QuestionHandlerRunsEvents` failed once in the native run of 7d9c59d3 with Qt 6, because a click right after a question opened had no effect. It has nothing to do with these changes, and passed 8 times alone and in a second full run.

**Not tried**: a graphics card, Windows and macOS, as in step 24. The constants were only measured with software OpenGL.

### 26. Fourth merge of upstream master; `--mcp` renamed to `--mcp-http` — 2026-12-29

4 more commits, 72b5bc56..51d79654, as a merge commit (cba678a1). New from upstream, only in builds with Python: which connectors fit together, pictures of single parts, filters for the search, adding many pieces at once, lists of parts, sizes of models, viewpoints and framing for
cameras, and **an MCP server of its own** without a window, started with `--mcp`. It's compared with ours [above](#upstreams-mcp-server-and-ours).

**Decided by the user**: upstream keeps `--mcp`, ours is renamed. Both servers stay for now.

**What is different for users**

- `leocad --mcp` is **`leocad --mcp-http`** now (f9e75814, before the merge). `--mcp-stdio`, `--mcp-port`, the preference and `.mcp.json` are the same. There is no alias.
- `--mcp` in our builds, without Python, ends with status 1, before there is a window or a port (46030341): "Unknown option: '--mcp'. --mcp needs a Python-enabled build of LeoCAD. For the MCP server in the window use --mcp-http or --mcp-stdio."
- With Python, `--mcp` starts upstream's server. Together with `--mcp-http` or `--mcp-stdio` it's refused. The preference *Enable MCP server* doesn't start anything then, nor is there a question about copies of unsaved work, because that code comes after upstream's server has taken over.

**Renamed**: the option, and `lcCommandLineOptions::mMcp`, which is `mMcpHttp`. Nothing else has the same name: upstream has `qt/lc_mcp.h` and `.cpp`, `lcMcpReader`, `lcPrepareMcpOutput()`, `lcRunMcp()`, `lcStartupMode::Mcp`, `docs/python-mcp.md` and `tests/python_mcp.py`, no settings.

**Conflicts**: one, in `lcApplication::Initialize()`. The message box about the renderer needs a window (upstream) and not `--mcp-stdio` (ours).

**Checked**

- The files that depend on `CONFIG+=python` but not on pybind11 compile with the option, with `qt/lc_mcp.cpp`, and so does a file with the calls of the new bindings, with Qt 5 and Qt 6 and without a warning. Nothing had to be changed.
- These calls also ran without a window, with both versions: adding pieces in one edit, taking it back, properties, cameras, selection, pictures of a model and a part, lists of parts, models, saving over the file that upstream reserves first, and opening. Our changes to the list of
  pieces, step images and notifications don't need the window there.
- The command line was compiled with the option too, and 12 combinations of options were tried with it. The refused ones are refused.
- **Nothing of ours gets to the interpreter**: no file that is opened, no project and no argument of our tools. `--mcp` can only be given on the command line, and what upstream's clients send is data for a fixed function.

**Different from upstream's documentation because of our changes**

- `Model.bounds` and `Camera.frame` use approximate sizes of submodels if a model has 50,000 parts or more, so they can be a bit too large.
- `save_image` fails with a message if a picture has too many pieces for one with all details.
- Our limits for submodels (250 levels, 500,000 with all copies) aren't checked when a script or upstream's server adds pieces. It can save a file that LeoCAD refuses to open again. *Tried* with 2^22 copies. This was already so for scripts since step 20. Not changed.

New tests: `--mcp` without Python and together with the options of ours (`CommandLineMcp`, `test_headless_option`), also that the process ends with an error, writes nothing to standard output and starts no server.
Tests on 46030341, Qt 5 and Qt 6 alike: unit 294; integration 1814 offscreen (197 skipped) and 2009 native (2 skipped); process test 27 of 27; tool scripts 25 of 25; window tests 8 of 8. The rename alone, on f9e75814: 294, 1812, 2007, 26, 25 and 8.

**Not tried**: a build with Python, upstream's server itself and its tests (`tests/python_mcp.py`, `tests/python_bindings.py`), Windows and macOS.
