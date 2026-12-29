# Drawing large models

Projects with 50,000 pieces or more are drawn in another way than smaller ones, so that one with 1 million pieces can be
used and one with 10 million can still be opened, looked at and edited. Smaller projects are drawn piece by piece like before.
The measurements are in [tools/mcp/README.md](../tools/mcp/README.md).

What counts is the model in the view: its pieces and the ones of its submodels at each place where they are used, without hidden ones. That isn't always the
number that `get_project` reports for the whole project. A small submodel of a large project is drawn like a small project when it's opened by itself.

## What was slow

- Each piece needs one to three draw calls (its surface, the lines on its edges, and conditional lines), and each of them sets the
  color and the matrix again. That took about 2.7 s in each frame with 100,000 pieces and software OpenGL, and grows with the number of pieces. A graphics card
  doesn't help much, because the time is spent on the processor.
- The size of the whole model was calculated from all pieces for the grid, for each step of the mouse that turns the camera, and for each edit of any model. Each
  edit also made a sorted list with one entry for each piece to find out which parts have to be loaded.
- Projects of this size are fields of sections with up to 2,000 pieces, and nearly all sections are different. Drawing the same submodel
  several times with one call wouldn't help.

## What LeoCAD does now

`lcModelProxy` (`common/lc_modelproxy.h`) belongs to a model and remembers what is needed to draw and measure it without looking at its
pieces: its size, the number of pieces with the ones of its submodels, the parts that it uses, its submodels, and the simplified geometry. In this order, each
submodel that isn't edited in the view

1. isn't drawn if its box is outside of the view (`lcScene::IsVisible`). Its own submodels aren't looked at either.
2. is a single mesh with one draw call if it's far away (`lcScene::AddProxy`). The pieces fill the cells of a grid of 10x10x8 units, half a stud and a plate, and the faces between full and empty
   cells are joined to larger ones with the same color. Larger cells for models that are further away have the average color of the ones that they
   replace, separately for each side. The cells are never larger than 1.5 pixels. A model that only has bricks, plates and tiles in line with the grid
   is exactly the same without its studs, so this is used up to 2.5 pixels for a cell. Translucent pieces aren't part of the mesh and are still drawn one by one, because
   how much can be seen through them depends on the number of them behind each other. A submodel without a color of its own that is placed with a translucent color is
   drawn piece by piece.
3. is drawn piece by piece if it's closer, but without pieces that opaque boxes cover on all six sides, because these can't be seen. Parts that are
   smaller than about 8 pixels for a stud have no lines on their edges, which would hide the colors, and use the low level of detail.

The geometry is made when it's needed first, on all processors, and is in its own buffers on the graphics card. If they need more than 512 MB, the ones that weren't used
in the last 30 frames are released, the oldest first. A frame of the preview or a thumbnail counts too.

## Many pieces in the same place

A file with a few KB can have 500,000 submodels, or a billion pieces in them, because each model can use the next one many times. If they are all in the same
place, nothing is outside of the view or small, and each one covers a large part of the picture. A window needed up to a minute for it then, and 4 GB of memory,
which was the work that software OpenGL (llvmpipe) puts in a queue.

`lcScene` counts what the pieces of submodels cost while they are added: one for each mesh, and more for large ones and ones with many vertices. There is a limit of 200,000, or 1 more
for every 16 pixels, which is about 10 s with software OpenGL. No normal model that was tried needs as much. If a model does, all of its submodels are added again (`lcScene::EndLimited`)

1. without copies of a submodel or mesh with the same color in exactly the same place, except that translucent ones are drawn up to 16 times. This looks the same, only where pieces with
   different colors are in the same place it can be another one of them that is seen.
2. if it's still too much, without copies that are closer than 1, 4, and at last 16 pixels, and with simplified geometry also for submodels that are close.
3. if this isn't enough either, only until the limit is reached. The rest is missing in the picture.

The pieces of the model or submodel that is edited are always drawn, their number is the one of the lines in the file.
Images that have all details, such as exports and instructions, only use the first step. An image that would still need more than 20 million fails, and so does one of
`get_snapshot` with `detail` set to `exact` above 1.5 million, which takes about a minute.

## When a picture can be different

Steps 2 and 3 change what can be seen a little: no studs or lines from far away, and mixed colors where several pieces are in one pixel. They
are only used for the views of the window and `get_snapshot`, unless it is called with `detail` set to `exact`, and not

- in projects with less than 50,000 pieces,
- if "Mesh LOD" is off in the preferences,
- in the wireframe mode,
- for image exports, instructions, printing and thumbnails. These only leave out what is outside of the image.

The model that is edited in a view is always drawn piece by piece, and so are selected or highlighted pieces in it.
A selected submodel can be a single mesh, with the color or the outline of the selection.

## Highlighting problems

*View > Highlight Problems* tints pieces one by one, and simplified geometry can't show the color of a single piece. So a piece is only marked
where it's drawn with its own mesh: in the model that is edited, and in the submodels that are close enough. Zoom in to see the others.

The model is copied on the thread of the window, and the check of the copy runs on another one. Measured with an Intel Core Ultra 5 335 and bricks, plates,
tiles and slopes in one model, and with the Sydney park:

| Parts | Copy, window waits | Check, in the background |
|---|---|---|
| 50,000 | 4 ms | 1.3 s |
| 250,000 | 17 ms | 6.4 s |
| 1,000,000 | 67 ms | 28 s |
| 1,250,000 in submodels (Sydney) | 91 ms | 7.6 s |

Models with more than 500,000 parts are only checked when somebody asks for it. By these numbers the copy takes 35 ms for them, so it stays below 100 ms on
computers that are much slower.

## Changes

Nothing is updated at the time of an edit. `lcPiece::SetChanged()` and the functions of `lcPieceList` count the changes of the pieces of a
model, each mesh has its own number, and there is one for the colors. When a proxy is needed, it compares these numbers with the ones that
it was made from, and is only made again if they are different. A model has a new revision when one of its submodels does. If nothing at all has changed
since the last frame, not even this is done.

**A new function that changes a piece has to call `lcPiece::SetChanged()`**, and one that changes the pieces of a model has to go through `lcPieceList`. The
tests in `tests/lc_render_test.cpp` make a change, and compare the picture with the one of a new project with the same contents.

## OpenGL

There are two ways to draw, chosen for each submodel in each frame:

| | Simplified geometry | Piece by piece |
|---|---|---|
| Used for | far submodels of large projects | everything else |
| Needs | the shaders `fakelit_vertex_color_*.glsl`, 32 bit indices | what LeoCAD always needs |

If the new shader doesn't compile, or there are no 32 bit indices, LeoCAD draws everything piece by piece, still without what is outside of the view or covered. OpenGL 2.1 and
OpenGL ES 3 always have 32 bit indices, and OpenGL ES 2 has them with the extension `GL_OES_element_index_uint`. Nothing else is needed from the driver, there are
no instanced draw calls. This wasn't tried with OpenGL ES.

## What is still slow

- One model with more than 50,000 pieces in it. The one that is edited is drawn piece by piece, and only its submodels are simplified.
- Many translucent pieces, which are never simplified.
- A view that shows many sections close enough to need all of their pieces, about 30,000 draw calls for 100,000 pieces.
- The first frame of a view that needs a lot of new geometry. With a town of 10 million pieces that takes up to 5 s, later ones up to about a second.
- Opening, saving and memory are still in proportion to the number of pieces.

## Measuring

If the environment variable `LEOCAD_FRAME_LOG` has the name of a file, LeoCAD adds a line with the time and the number of draw calls of each frame to it.
`limit_level` isn't 0 if copies or details were left out. `tools/mcp/bench.py` uses this, and turns the camera with the mouse in an X server of its own.
