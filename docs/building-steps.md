# Building steps

## Suggested steps

*Piece > Suggest Steps...* sorts the pieces of the model into building steps. The window shows the steps, their parts and what could be difficult to build. Nothing is changed until you choose *Apply*, which
replaces all steps of the model as one undo step. The positions of the pieces don't change. MCP clients use [`suggest_steps`](mcp.md#suggesting-steps).

**It's a first draft.** Look at the steps afterwards, and move pieces to other steps in the timeline. It works like this:

- From the bottom to the top. A piece is added when it stands on the lowest level or is connected to a piece that is already there, so only groups that nothing holds begin in the air.
- Parts of the model that aren't connected are built one after the other, the largest first, but not before the ones below it.
- Equal pieces go together, and pieces near the last step come first. *Pieces per step* limits the size of a step, and not more than two pieces are stacked in one.
- If the parts library doesn't say how a part is connected, or only knows its studs, LeoCAD counts it as held by the pieces that it touches, or by the ones below it.
- A submodel is one piece. Open it to suggest steps for it. Use submodels for parts that a person would build on their own, such as a door or a vehicle: LeoCAD doesn't find them by itself.

The report has two numbers, also for the steps that the model has now:

- **Pieces below others**: they go below or into pieces that are already there. Some have to, such as a lamp below a roof, the others can be hard to put in place. This compares boxes, so it also counts pieces that fit.
- **Pieces that aren't held**: nothing in this step or the ones before connects them. Models with loose parts always have some.

If *Keep connected pieces together* is off, the pieces are only sorted by height. Then no piece goes below another one, but more of them are in the air.

It doesn't know if new pieces can be seen, if a wall is already in the way of the hand, or if it's easier to build something upside down. Models with more than 200,000 pieces (1 million parts with the ones in submodels) are
refused, and so are ones that take longer than a minute. In a test, 100,000 1x1 plates next to each other took 8 seconds and 200,000 of them 28 seconds. Models with many pieces above each other take longer: one stack of 20,000 plates
took 18 seconds, 50 stacks with 100,000 plates 52 seconds, and 20,000 bricks in the same place 55 seconds. Larger ones of this kind, or a slower computer, can reach the minute. If that happens nothing is changed, and submodels help.

In such crowded places LeoCAD only looks at a part of the pieces around another one: up to 200 that a piece without known connections touches, and 500 below it. These suggestions
needed up to 0.1 GB of memory, and with these limits it can't be more than about 2 GB. If there isn't enough, this is an error, too.

## Steps in files

The steps of a model are saved as LDraw lines, so that other programs can read them:

- `0 STEP` ends a step. Many programs also write it after the last piece. LeoCAD keeps empty steps at the end of a file, but if the model gets fewer steps it only keeps one of them.
- `0 ROTSTEP ...` ends a step, too. Other programs write it instead of `0 STEP` if the step is shown from another side. Directly after a `0 STEP`, or before the first piece, it only has the
  rotation and doesn't end another step. **LeoCAD doesn't use the rotation**, but keeps the line at the end of its step, also when
  steps are inserted or removed before it, or when pieces are added to it. A step can only have one: if several become one, the line of the step with the most pieces stays. The line is also removed if none of the pieces stay in
  the step, for example with new suggested steps: then *Suggest Steps* and `suggest_steps` say how many rotation steps are removed. Undo brings them back. Versions up to 26.09 don't read it as the end of a step, so files
  with this line have more steps now.

## Instruction data in files

How the building instructions show a model is saved in lines that begin with `0 !LEOCAD INSTRUCTIONS`. Other programs ignore them, and a model without such data is saved as before. **LeoCAD reads, keeps and saves
these lines, but nothing uses or sets them yet**: the pages of the instructions window will. Versions up to 26.09 drop the lines when they save a file.

```
0 !LEOCAD INSTRUCTIONS PAGE SIZE 210 297 MARGINS 12.7 12.7 12.7 12.7 ROWS 1 COLUMNS 1 DIRECTION HORIZONTAL
0 !LEOCAD INSTRUCTIONS SHOW STEP_NUMBER 1 PARTS_LIST 1 BOM 1 HIGHLIGHT 1
0 !LEOCAD INSTRUCTIONS STEP 2 VIEW 30 135 0 ZOOM 1.2
0 !LEOCAD INSTRUCTIONS STEP 2 PAGE_BREAK
0 !LEOCAD INSTRUCTIONS STEP 3 VIEW -30 45 0 ZOOM 1 ONLY
0 !LEOCAD INSTRUCTIONS STEP 4 HIDDEN
```

- `PAGE` has the size and the margins (left, top, right, bottom) in millimeters, how many steps are on a page, and if the next step is to the right (`HORIZONTAL`) or below (`VERTICAL`). `SHOW` has what is drawn: `1` or `0`.
  They come after the header, and only the ones of the main model count. They are only written if something isn't the default, which is what the example shows for both.
- `STEP` lines come after the pieces, and have the number of the step, like the key frames of cameras.
  - `VIEW` is the direction of the camera (latitude, longitude and roll in degrees) and the zoom, where 1 fits the model. It's used until the next step that has a view, or with `ONLY` for this step.
  - `PAGE_BREAK` starts a new page with this step. `HIDDEN` leaves the step out, its pieces appear with the next one that is shown.
- The numbers move along when steps are inserted or removed. If a step is removed, its view goes to the next step that needs it. Suggested steps replace the data of the old ones. All of this can be undone.
- Sizes from 20 to 2000 mm, up to 10 rows and columns, a zoom from 0.05 to 20, latitudes up to 90 and other angles up to 360 degrees. Numbers outside of these limits and unknown words are ignored, and not saved again.

## Where the instruction data is used

The Instructions window, *File > Print...* and the tools for AI assistants use these lines, and the window and the tools can change them. See [instructions.md](instructions.md), also for lines of later versions and for
the data of steps that a model doesn't have any more.
