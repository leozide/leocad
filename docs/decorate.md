# Decorating parts

A decorated part is a part of the library with a picture on one of its faces: a sign on a tile, a grille on a slope, a print on a minifig torso. The part and its picture are saved in the project, so the `.mpd` file has everything.

## In the window

Select one or more pieces and choose *Piece > Decorate Part...*.

- **Part**: the parts of the selection. All selected pieces of this part are replaced. A piece that has a picture already starts again without it.
- **Face**: the flat faces of the part, the largest one first, with their width and height in LDraw units. A stud is 20 units wide. The names are the ones of the viewpoints: *Left* is the side that *View > Viewpoints > Left* shows.
- **Picture**: a PNG or JPEG file. Transparent areas of a PNG file show the color of the piece.
- **Fit**, **Position**, **Scale** and **Rotation** move the picture on the face. What is outside of the face is cut off.
- **Description**: the name of the new part in the parts list, up to 200 characters. It can't start with `!` or with a word that is a command in LDraw files, such as `FILE`, `STEP` or `BFC`.

The preview shows the result, drag it to turn the part. *OK* replaces the pieces as one undo step. The new part stays in the project after undo, see [below](#parts-that-are-not-used).

## Which faces can be decorated

Only flat faces that can be seen from outside. These are left out:

- curved faces, such as minifig heads, round bricks, dishes and curved slopes. The flat sides of a curved slope can be used.
- faces with studs, and rims with a hole in the middle, such as the bottom of a brick.
- faces inside of a part, and ones that are smaller than 3 units on a side or 60 square units.

Panels, windows and minifig legs have several faces on a side, which are numbered: `front`, `front2`. Parts that have a picture of their own in the library can't be decorated.

A part can only have one picture. For a picture on two sides, or on several pieces, make one part for each.

## Pictures

- PNG and JPEG files of up to 8 MiB, 8192 pixels on a side and 32 megapixels. Damaged files are refused.
- The picture is saved again with 8 pixels for each LDraw unit, and at most 1024 on a side: 512 x 512 for the top of a 2 x 2 tile. Comments, places and other data of the original file are not saved. Photos of a phone are turned
  the right way up.
- Pictures in LDraw files are always PNG, which is much larger than JPEG for a photo. If the picture has more than 384 KiB, it's made again with at most 512 pixels on a side. Drawings and signs stay below that.
- A project can have 64 pictures with 32 MiB together. The ones of parts that no piece uses are not counted.

The first limits are also used for pictures in files that are opened. One file can have 4096 pictures with 256 megapixels together. Pictures that are refused stay in the file, and the part is drawn without them. A warning names them
when the file is opened, also in the result of `open_project`.

The largest files that these limits allow were opened and drawn with less than 3 GB of memory for all of LeoCAD: 8 pictures of 32 megapixels with 16 bits for a color needed 2.9 GB, and 4096 parts with a picture of 256 x 256 pixels each 2.4 GB. A file
with 10,000 parts and tiny pictures needs 0.5 GB. If there isn't enough memory for a file, LeoCAD usually refuses it and keeps the project that was open,
but it can also crash, because Qt itself doesn't handle this everywhere.

## Parts that are not used

A decorated part that was made since the project was opened is only saved if a piece uses it, in any model of the project. Until then it stays in the project, so that it can be placed and undo and redo have it. If there are more than 64 parts like this,
or 32 MiB of pictures, the oldest ones are removed, but not while undo or a view needs them.

These are always saved, also if nothing uses them: decorated parts that were in the file when it was opened, and parts that were changed with `put_model`, because they are like any other model of the project then. Making a part isn't an undo step, only
the change of the pieces is.

To remove a decorated part, use `decorate_part` with `remove`. There is no way to do it in the window.

## Pictures in other files

A model can also use a picture that isn't in its file (`!TEXMAP ... sign.png`). LeoCAD looks for it in this order:

1. the pictures in the file of the model
2. the folders `textures` and `parts/textures` next to that file
3. the folder `textures` of the parts library
4. the folder of the file
5. the other folders of the parts library

A name can have folders, such as `signs/stop.png` or `textures/stop.png`, as long as the picture is in one of these folders. Names that lead out of them (`../photos/me.png`), absolute paths, and names with a `\`, a `:` or
a device of Windows such as `NUL` are not read, because a file that somebody else made could show any picture of the computer to an MCP client. For the same reason, links to files or folders outside of the folder of the project are not followed, and neither are
links in the parts library that lead out of it. The parts library, and its folder for unofficial parts, can be links themselves.

**The folders `textures` and `parts/textures` can also be links**, so that several projects can share one folder. Then the pictures in the folder that the link is for are used, also in folders below it, but no other links in there that lead out of it.
This is what LeoCAD protects against, and what it doesn't:

- A *model file* from somebody else can't choose a folder. It only has names, and these are looked for in the folders above.
- LeoCAD never makes links, also not when it opens or imports a file of BrickLink Studio, and doesn't unpack projects. A link is only there if you made it, or if you unpacked an archive or copied a repository that has it.
- If you got a whole *folder* from somebody else, look for links in it before you open it: `textures` can lead to one of your folders, and then a model that knows the name of a picture in it (`.png` only) shows it, also to an MCP client.

A warning names the pictures that are refused, the ones that were not found, and the ones whose names have more than 255 characters, when the file is opened. *Who has such a model* has to copy the pictures to the folder `textures` next to the file. The export to POV-Ray also says which pictures are missing in the scene.

If a project is saved to another folder, its pictures are still shown until it's closed. After that they are only found if they are copied to the new folder too. The old folder isn't written to the file, and lines of earlier versions that
name one (`0 !LEOCAD MODEL ASSET_SOURCE`) are ignored, so a file of somebody else can't name a folder of this computer.

Before, a file with the same name in the folder `textures` was shown instead of the picture in the model.

## In parts lists

Decorated parts are listed as custom parts, with the part that they were made from, for example *Tile 2 x 2 with Stop Sign (custom print of 3068b.dat)*. The check for BrickLink says that they can't be ordered, and names the plain part.
Pieces are never replaced with the plain part in the list.

## In files

The part is an embedded file with the lines of the original part, which is a common way to share custom parts:

```
0 FILE 3068b-deco-0e058821.dat
0 Tile 2 x 2 with Stop Sign
0 Name: 3068b-deco-0e058821.dat
0 Author: ...
0 !LEOCAD PART BASE 3068b.dat
0 !LDRAW_ORG Unofficial_Part
0 !LICENSE ...
0 BFC CERTIFY CCW
1 16 0 0 0 1 0 0 0 1 0 0 0 1 s\3068bs01.dat
0 !TEXMAP START PLANAR -20 0 20 20 0 20 -20 0 -20 0e058821.png
0 !: 4 16 -20 0 -20 20 0 -20 20 0 20 -20 0 20
0 !TEXMAP FALLBACK
4 16 -20 0 -20 20 0 -20 20 0 20 -20 0 20
0 !TEXMAP END
0 !DATA 0e058821.png
0 !: iVBORw0KGgo...
```

- `0 !LEOCAD PART BASE` names the part that was decorated. LeoCAD uses its connections, so the new part can be attached like the original one. Other programs and older versions of LeoCAD skip the line as a comment.
  It only works with a part of the library, anything else is ignored and stays in the file.
- `!TEXMAP` and `!DATA` are commands of the LDraw standard. Programs that don't know them draw the lines after `FALLBACK`, so the part has no print there.
- LeoCAD reads the text of a new part back before it's added. If the part, its base part or its picture isn't the same then, nothing is changed.
- The author and the license of the original part stay in the file, because its shape is still their work.

LDView reads both commands by its documentation, but that was not tried. It isn't known what LPub3D and BrickLink Studio show. Studio has its own format for decorated parts.

## For AI assistants

`list_part_faces` and `decorate_part` do the same over MCP, see [mcp.md](mcp.md#decorating-parts).
