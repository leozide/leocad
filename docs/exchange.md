# Exchanging models and parts lists

## Opening files of BrickLink Studio

*File > Import > BrickLink Studio...* opens the model of an `.io` file as a new project. *File > Open*, the command line and dropping a file on the window work, too.

BrickLink didn't publish a description of this format. The import follows the [LDraw wiki](https://wiki.ldraw.org/wiki/IO) and was tried on 15 files from the internet, 13 of them saved by Studio 1.0 to 2.26. They look
like the pictures of the models in the files, but nobody has compared them with what Studio itself shows, so check the result. If something is wrong or a file doesn't open, use *File > Export As > LDraw* in Studio and open that file.

| In the file | In LeoCAD |
|---|---|
| Parts, colors, submodels and steps | the same |
| Names of submodels | the same with `.ldr` at the end, because LeoCAD needs an extension. See below for the ones that change |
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

Some models get another name, and the message lists them: LeoCAD doesn't tell upper and lower case apart, and finds models by the characters of Western European languages only. So the second one of `Sub` and `sub`
becomes `sub-2.ldr`, and the second one of two names with the same number of Cyrillic letters gets a number, too. All parts still use the right model. A file with two models of exactly the same name isn't
opened, because nobody can say which one its parts mean. The same goes for a part that isn't in a model. The error names the line in the model of the file.

**Limits.** A file can have up to 256 MB and 10,000 entries. The models and parts in it can have up to 256 MB each and 512 MB together, both as they are in the file and as LeoCAD uses them. They can have 10,000 models in each entry,
5,000 custom parts, 1,000,000 parts (the ones of a submodel count once), 10,000 different parts that LeoCAD doesn't know, 5,000,000 lines, and 10,000 cameras, lights and groups. A larger file is an error and the open project stays
as it is. A file inside these limits can still need much memory: the worst ones that we could make needed 5.3 GB, and minutes to open. A normal model needs much less, for example 1.1 GB for 95,549 parts. If the memory isn't
enough to read a file, that is an error, too, but LeoCAD can still end if there isn't enough left to show the model.

**Other files.** Nothing in a file is written to the disk, and opening it doesn't load other files of your computer, only the parts library. When you save the project it becomes an ordinary LDraw file, and LeoCAD looks for the parts of
such a file in the project, in the parts library, and then in the folder of the file. So a part that LeoCAD doesn't know, for example `roof.ldr`, is loaded from there if there is a file with this name when the saved project is opened.
Names with a folder, such as `../other/roof.ldr` or `C:\roof.ldr`, are changed to names without one when the `.io` file is opened, and the message lists them, so a saved project never loads files of other folders because of them.

MCP clients can use `open_project` and `import_models`, see [mcp.md](mcp.md#bricklink-studio-files).

## Opening the model in Blender

*Open in Blender* in the window of *File > Render > Blender* exports the model to a temporary folder that Blender reads it from. LeoCAD removes the folder when Blender ends. If you close LeoCAD first, the folder stays, because Blender may still need it. The same
goes for a Blender that ended in its first minute, because it can be a program that only starts the real one: then the folder is removed when you close LeoCAD, but not before the minute is over. A folder that stayed is in the
folder for temporary files of your system, has a name like `LeoCAD-` with some letters, and can be deleted when Blender is closed.

## Ordering the parts at BrickLink

*File > Export > BrickLink...* saves the parts of the main model and its submodels as a Wanted List, an XML file that can be uploaded at
bricklink.com with *Want > Upload > Upload BrickLink XML format*. LeoCAD itself never connects to BrickLink.

**Check the list after the upload.** The numbers come from the data that LeoCAD has, and nobody has tried yet which of them BrickLink accepts. Upload a small list first.

### Numbers of the parts

BrickLink has other numbers than LDraw for many parts, mostly for printed ones and stickers. LeoCAD uses the first number that it finds in:

1. a file `ldraw2bl.txt` in the folder of the parts library, if you have one, see below.
2. the keywords of the part in the parts library. About 11,000 of the 25,000 parts have a BrickLink number there.
3. the table that comes with LeoCAD. It has parts without a number in the library, and some of its numbers come from what BrickLink Studio writes in its files.
4. the same places for the part that replaced it, if the part was moved to another number.

If there is none, the list has the LDraw number. For ordinary parts it's nearly always the same one.

A single sticker is exported as the sheet that it's on, once for all of its stickers.

The left and the right leg of a minifigure with a print often share a number for the hips with both legs. Two legs of the same color are one part in the list then.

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

## Parts lists as CSV and HTML files

*File > Export > CSV* writes a table for spreadsheets. Names of parts and models can come from a file that somebody else made, and a spreadsheet runs a cell that begins with `=`, `+`, `-` or `@` as a formula. Such a cell, and one that begins with a tab, gets an
apostrophe in front: `'=SUM(1)`. All other cells are the same as before. Names of files with commas, spaces or quotes are in quotes now, they were several columns.

In HTML files all names are shown as text, also if they look like HTML.

## Finding sets with a part

*Piece > Find Sets with This Part...* shows the numbers of LEGO sets that contain the selected part. The command is also in the context menus of the 3D view and of the parts list.

The numbers come from the notes that the authors of the parts library wrote. About half of the parts have some, mostly printed parts, stickers and parts of only a few sets.
**There is nothing about ordinary bricks and plates**, and a list is never complete: if LeoCAD shows no sets, there can still be many.

**The list is what these notes say, nobody checked it.** Some of them are not numbers of sets, but of parts and books, or names of events. LeoCAD shows what looks like a number of a set in a catalog: up to 7 digits, with a letter
from A to D, a "K" in front or a version such as `-1` where the notes have one, or a short name with a number, such as `comcon023-1` or `BL19003`. So a number with one or two digits is listed, too: there are old sets
like that. In the complete parts library of the tests, this leaves out 17 of 5619 different values: 5 numbers of parts, 6 of books, and 6 names of events or series.

LeoCAD doesn't use the internet for this. MCP clients can use `find_sets`, see [mcp.md](mcp.md#finding-sets).
