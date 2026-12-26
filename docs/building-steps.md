# Building steps

## Suggested steps

*Piece > Suggest Steps...* sorts the pieces of the model into building steps. The window shows the steps, their parts and what could be difficult to build. Nothing is changed until you choose *Apply*, which
replaces all steps of the model as one undo step. The positions of the pieces don't change. MCP clients use [`suggest_steps`](mcp.md#suggesting-steps).

**It's a first draft.** Look at the steps afterwards, and move pieces to other steps in the timeline. It works like this:

- From the bottom to the top. A piece is added when it stands on the lowest level or is connected to a piece that is already there, so only groups that nothing holds begin in the air.
- Parts of the model that aren't connected are built one after the other, the largest first, but not before the ones below it.
- Equal pieces go together, and pieces near the last step come first. *Pieces per step* limits the size of a step, and not more than two pieces are stacked in one.
- A submodel is one piece. Open it to suggest steps for it. Use submodels for parts that a person would build on their own, such as a door or a vehicle: LeoCAD doesn't find them by itself.

The report has two numbers, also for the steps that the model has now:

- **Pieces below others**: they go below or into pieces that are already there. Some have to, such as a lamp below a roof, the others can be hard to put in place. This compares boxes, so it also counts pieces that fit.
- **Pieces that aren't held**: nothing in this step or the ones before connects them. Models with loose parts always have some.

If *Keep connected pieces together* is off, the pieces are only sorted by height. Then no piece goes below another one, but more of them are in the air.

It doesn't know if new pieces can be seen, if a wall is already in the way of the hand, or if it's easier to build something upside down. Models with more than 200,000 pieces (1 million parts with the ones in submodels) are
refused, and so are ones that take longer than a minute. 100,000 pieces take 3 to 8 seconds, 200,000 pieces 13 to 37 seconds.

## Steps in files

The steps of a model are saved as LDraw lines, so that other programs can read them:

- `0 STEP` ends a step. Many programs also write it after the last piece. LeoCAD keeps empty steps at the end of a file, but if the model gets fewer steps it only keeps one of them.
- `0 ROTSTEP ...` ends a step, too. Other programs write it instead of `0 STEP` if the step is shown from another side. Directly after a `0 STEP`, or before the first piece, it only has the
  rotation and doesn't end another step. **LeoCAD doesn't use the rotation**, but the line stays in the file as it is. Versions up to 26.09 don't read it as the end of a step, so files
  with this line have more steps now.
