# Exchanging models and parts lists

## Ordering the parts at BrickLink

*File > Export > BrickLink...* saves the parts of the main model and its submodels as a Wanted List, an XML file that can be uploaded at
bricklink.com with *Want > Upload > Upload BrickLink XML format*. LeoCAD itself never connects to BrickLink.

**Check the list after the upload.** The numbers come from the data that LeoCAD has, and nobody has tried yet which of them BrickLink accepts. Upload a small list first.

### Numbers of the parts

BrickLink has other numbers than LDraw for many parts, mostly for printed ones and stickers. LeoCAD uses the first number that it finds in:

1. a file `ldraw2bl.txt` in the folder of the parts library, if you have one, see below.
2. the keywords of the part in the parts library. About 11,000 of the 25,000 parts have a BrickLink number there.
3. the table that comes with LeoCAD.
4. the same places for the part that replaced it, if the part was moved to another number.

If there is none, the list has the LDraw number. For ordinary parts it's nearly always the same one.

A single sticker is exported as the sheet that it's on, once for all of its stickers.

The left and the right leg of a minifigure with a print often share a number for the complete pair, so the list has two pairs. Change the quantity after the upload.

### Colors

LeoCAD knows the BrickLink numbers of 148 LDraw colors. Parts in other colors are in the list without a color, so any color matches. These are mostly colors that LDraw added in the last years,
and the colors 16 and 24, which are not real ones.

### Your own numbers

`ldraw2bl.txt` is a JSON file, and has the BrickLink numbers of the parts and colors that you want to add or change by their LDraw numbers:

```json
{
	"Parts": { "3001": "3001" },
	"Colors": { "353": "220" }
}
```

The numbers above are only an example, look up the real ones in the catalog of BrickLink.

### Problems

If some parts can't be ordered as they are, LeoCAD shows them before the file is saved:

- *Not exported*: the parts library doesn't have the part, or it's drawn in the project.
- *Probably has another number at BrickLink*: a print, a sticker, or a part with a number that LDraw made up, and nothing says which number BrickLink has.
- *Only a piece of another part, or an obsolete one*: BrickLink may only have the complete one, for example a motor instead of the half of its case.
- *Not made by LEGO*.
- *Exported without a color*.

*Export Anyway* saves the list without the parts that are not exported. *Select Pieces* closes the window instead and selects the pieces of the selected rows, or
of all rows, so that you can change their color or replace them. If the parts are in a submodel, the submodel is selected.

LeoCAD doesn't know if a part was ever made in its color.

MCP clients can use `export` with the format `bricklink`, and `get_parts_list` with `check`, see [mcp.md](mcp.md#ordering-the-parts).

## Finding sets with a part

*Piece > Find Sets with This Part...* shows the numbers of LEGO sets that contain the selected part. The command is also in the context menus of the 3D view and of the parts list.

The numbers come from the notes that the authors of the parts library wrote. About half of the parts have some, mostly printed parts, stickers and parts of only a few sets.
**There is nothing about ordinary bricks and plates**, and a list is never complete: if LeoCAD shows no sets, there can still be many.

LeoCAD doesn't use the internet for this. MCP clients can use `find_sets`, see [mcp.md](mcp.md#finding-sets).
