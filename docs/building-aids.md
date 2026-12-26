# Building aids

## Mirroring pieces

*Piece > Mirror...* (Ctrl+M) flips the selected pieces left to right, front to back, or upside down. Use it to build
only one half of a car, a plane or a building.

1. Select the pieces of the finished half, and choose *Piece > Mirror...*.
2. Choose the direction, and the place of the mirror: one side of the selection, its center, the focused piece, or a
   coordinate, such as 0 if the model is built around the origin.
3. Leave *Keep the original pieces* on to add the other half, or turn it off to change the selected pieces themselves.

The result only has parts that exist. Symmetric parts are turned, wings, doors and other parts with a left and a right
version are replaced with the other one, and a submodel that isn't symmetric is replaced with a mirrored copy, for example
`wing mirrored.ldr`. Mirroring the copy again uses the original submodel.

Some parts have no mirror image. LeoCAD puts them as close as possible to the right place and shows a list of them, with a
button to select them. The list also has prints that are not mirrored, and hoses and pieces with key frames, which stay as they are.

Undo restores the pieces, but new submodels stay in the project. Delete them in *Submodel > Submodels...* if
you don't need them.

MCP clients can do the same with the op `mirror` of `edit_model`, see [mcp.md](mcp.md#mirroring-pieces).
