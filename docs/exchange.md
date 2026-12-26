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

MCP clients can use `export` with the format `bricklink`, and `get_parts_list` with `check`, see [mcp.md](mcp.md#ordering-the-parts).
