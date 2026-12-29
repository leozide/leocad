# Building aids

## Mirroring pieces

*Piece > Mirror...* (Ctrl+M) flips the selected pieces left to right, front to back, or upside down. Use it to build
only one half of a car, a plane or a building.

1. Select the pieces of the finished half, and choose *Piece > Mirror...*.
2. Choose the direction, and the place of the mirror: one side of the selection, its center, the focused piece, or a
   coordinate, such as 0 if the model is built around the origin.
3. Leave *Keep the original pieces* on to add the other half, or turn it off to change the selected pieces themselves.

The result only has parts that exist. Symmetric parts are turned, wings, doors, stickers and other parts with a left and a right
version are replaced with the other one, and a submodel that isn't symmetric is replaced with a mirrored copy, for example
`wing mirrored.ldr`. Mirroring the copy again uses the original submodel.

Some parts have no mirror image. LeoCAD puts them as close as possible to the right place and shows a list of them, with a
button to select them. The list also has prints that are not mirrored, and hoses and pieces with key frames, which stay as they are.

Undo restores the pieces, but new submodels stay in the project. Delete them in *Submodel > Submodels...* if
you don't need them.

MCP clients can mirror pieces with the op `mirror` of `edit_model`, see [mcp.md](mcp.md#mirroring-pieces).

## Connecting pieces

Pieces snap to the connections of others: studs, pins and axles in holes, clips on bars, the two halves of a hinge, and balls in sockets. Drag a selected piece
by the end that you want to connect, for example by the fingers of a hinge plate, to the place where it belongs. To insert a new hinge plate, ball or socket, move the mouse over the
other half of the joint. Studs and other connections next to the mouse are used first. See
[connection-snap.md](connection-snap.md) for the details. This needs the connection library, *Help > About* says if it's there.

### Turning a hinge

*Piece > Pivot Point to Connection* moves the pivot point of the selection to the place where it's connected to the other pieces:

1. Select everything that turns, for example the lid of a box with its half of the hinge.
2. Choose *Piece > Pivot Point to Connection*. The blue arrow is the axis of the hinge, bar or pin now. A ball has no axis, so the arrows keep the direction of the piece.
3. Drag the blue handle next to the piece, or use the rotate tool. *Rotation Snap* in the toolbar sets the steps. The connection data doesn't have the angles where a click hinge clicks, most of them are
   22.5 degrees apart.

If the selection is connected at more than one place it can't turn on its own, and the status bar says so. Select more pieces, or repeat the command to use the
next place. Studs are the last ones.

The tools use this pivot point with any of the transform options, which stay as they are: the selected pieces always move and turn together, along the axes of the connection. This ends when
another piece gets the focus, or when you change *Relative Transforms* or *Separate Transforms*. *Reset Pivot Point* moves the pivot point back to the origin of the piece.

MCP clients can connect pieces with `attach`, see [mcp.md](mcp.md#connecting-pieces). It uses the same data and the same rules.

## Highlighting problems

*View > Highlight Problems* checks the model after each change and shows what can't be built:

- **Red** pieces overlap another one.
- **Orange** pieces are loose: nothing connects them to the parts that stand on the ground, which is the lowest point of the model.

Pieces in submodels are marked, too. The colors are only in the window, never in saved pictures or instructions, and a
selected piece has the color of the selection instead.

The status bar shows the numbers, with "..." while a change isn't checked yet. The whole model is checked, including the
steps after the current one.

**"Hold not checked"** is the number of parts that LeoCAD can't tell about: they touch others or have a stud in the right place, but there is no
connection data for one of the parts. They are not marked. Hold the mouse over the numbers to see which parts have no data. If there are
many, the connection library is probably missing, see [connection-snap.md](connection-snap.md#loading-connection-definitions).

Click the numbers, or use *View > Toolbars > Problems*, for a list of the problems with their steps and submodels. Select a row to select its pieces and zoom in on them. For
a part in a submodel, the submodel is selected. The list has the first 1,000 problems of each type.

In projects with 50,000 pieces or more, submodels that are far away are drawn [simplified](large-models.md#highlighting-problems), without the colors of single pieces, so the list can have
problems that the window doesn't show yet. Zoom in further on the selected submodel to see them.

The check runs in the background. Models with more than 500,000 parts are too large to do it after each change, so the status bar only
says that. *Check Now* in the list checks them once. See [large-models.md](large-models.md#highlighting-problems) for the details. MCP clients can use `check_model`, see
[mcp.md](mcp.md#checking-a-model), which finds the same problems.
