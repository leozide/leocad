# Exchanging models and parts lists

## Opening files of BrickLink Studio

*File > Import > BrickLink Studio...* opens the model of an `.io` file as a new project. *File > Open*, the command line and dropping a file on the window work, too.

BrickLink didn't publish a description of this format. The import follows the [LDraw wiki](https://wiki.ldraw.org/wiki/IO) and was tried on 15 files from the internet, 13 of them saved by Studio 1.0 to 2.26. They look
like the pictures of the models in the files, but nobody has compared them with what Studio itself shows, so check the result. If something is wrong or a file doesn't open, use *File > Export As > LDraw* in Studio and open that file.

| In the file | In LeoCAD |
|---|---|
| Parts, colors, submodels and steps | the same |
| Names of submodels | the same with `.ldr` at the end, because LeoCAD needs an extension |
| Custom parts of LDraw lines | models of the project that count as one part |
| Custom parts that the parts library has, too | the ones of the parts library |
| Parts with a name that only Studio has, such as `bl_98138pb174.dat` | the part of the parts library that has this BrickLink number, if there is only one |
| Other parts that the parts library doesn't have | the shape from the file as a model of the project, without its print, or a placeholder if the file has none |
| Colors that LeoCAD doesn't have | gray |
| Pictures on parts, and textures | left out |
| Instructions, pages, settings for pictures, and everything else | left out |

LeoCAD shows a list if something is different or left out. The project has no file name, so *Save* asks for one and the original is never changed. LeoCAD can't write `.io` files, but Studio can import LDraw files.

Older versions of Studio encrypt their files, all with the same password, which is
[published on the LDraw wiki](https://wiki.ldraw.org/wiki/Category:BrickLink_Studio). LeoCAD uses it by itself. The newest encrypted file that was tried is from Studio 2.23, and files from 2.24 on aren't encrypted.
LeoCAD only reads the traditional encryption of ZIP files, which all of them have.

Files can have up to 256 MB, 10,000 entries, 256 MB for each model or part, 512 MB for all of them, and 5,000 custom parts. Nothing in a file is written to the disk, and nothing in it can load other files of your computer.

MCP clients can use `open_project` and `import_models`, see [mcp.md](mcp.md#bricklink-studio-files).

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
- *Only a piece of another part, or an obsolete one*: BrickLink may only have the complete one, for example a motor instead of the half of its case. A printed minifig leg without the other leg
  is also here: BrickLink only has both of them with the hips, so a left and a right leg with the same print and color are exported as one part, and a single leg as a complete one.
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

Some of these notes are not numbers of sets, but of parts and books, or names of events. LeoCAD only shows what looks like a set: 3 to 7 digits, with a letter from A to D, a "K" in front or a
version such as `-1` where the notes have one, and the names that catalogs use for sets without a number, such as `comcon023-1`. In the complete parts library of the tests this leaves out 33 of 5620 different values.

LeoCAD doesn't use the internet for this. MCP clients can use `find_sets`, see [mcp.md](mcp.md#finding-sets).
