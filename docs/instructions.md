# Building instructions

*File > Instructions...* shows the pages of the building instructions of the project, and saves them as a PDF file, as pictures or on paper. The pages are made from the steps of the models, see
[building-steps.md](building-steps.md) if your model has none. They are updated from the models each time, so there is no second file to keep up to date.

## What is on the pages

- The steps come in the order in which the model is built. A submodel has pages of its own right before the step that uses it first, with its name as the title. `2× wall` means that two of it are built for this step.
  If the step is in a submodel that is built several times itself, they are all counted: for three houses with two doors each, the title is `6× door`. The parts lists have the pieces for one of them.
  If a later step uses it again, its parts list says on which page it was built.
- Each step has its number, its new parts and a picture. The picture shows all pieces up to this step and is never cut off, unless you zoom in. New pieces have an orange outline. There is none in the first
  step of a model, where everything is new.
- The parts of a step are drawn at the same scale on all pages, except for parts that are too large, and for steps with so many parts that they need to be smaller. If there is no room for the parts at half of the
  size, they get pages of their own before the step.
- A small submodel can be a **callout** instead: a box next to the step that uses it, with all steps of the submodel and `4× window` as the title if four of them are needed. It has no pages of its own then, and its parts are
  only in the box, not in the parts list of the step.
- The last pages list all parts with their colors, numbers of pieces and part numbers.
- A model starts on a new page. If there are several steps on a page, they fill it across or down.
- Steps without anything new are left out, and so are hidden pieces.

The pages look the same with any preferences for colors, edges and shading. The edge lines of large models are thinner, and there are none if they would cover the pieces. Transparent, textured and custom parts are drawn as in the window.

## The window

The pages are on the left. Click a page to see it. On a page with several steps, click a step to select it.

- **Drag the model to turn it, use the mouse wheel to zoom.** The next steps of this model have the same view, until a step with a view of its own. Check *View for this step only* if they should not. The
  controls on the right have the same as numbers, *Use View of Main Window* takes the direction from there, and *Use View of Earlier Steps* removes the view of the step.
- *Start a new page* puts a page break before the step. *Show with the next step* leaves the step out, and its pieces come with the next one. To get it back, select that next step and click *Show Hidden Step*.
- *Callouts* has the submodels that the step uses. Check one to show it as a callout, in all steps of this model that use it, or only in this step if *In all steps of this model* isn't checked. If this isn't possible, the text
  below says why, and the submodel has pages of its own.
- The settings of the pages are for the whole project: the size of the paper, margins, steps on a page, and what is drawn.
- *Export PDF...* and *Export Images...* ask for the pages and the resolution. Pictures get a number each, such as `house-001.png`. An export can be canceled, and then there is no new file, and an old one is not changed.
- All changes are saved in the model file and can be undone, here with *Undo*, and in the main window for each model.

The window can stay open while you go on with the model. It shows changes a moment later, and stays at the step that you see, also if other steps are added before it. If the step is removed, it shows the one that is next to it.
If you open another project, the window shows the pages of that one.

- A number that you are typing, or a view that you are turning, belongs to the step where you started, even if the step has another number by then. If the step is removed meanwhile, nothing is changed, and the line at the bottom
  says so.
- *Undo* in this window only undoes changes that were made in it, the last one first. If the same model was changed somewhere else after that, *Undo* is disabled, and *Undo* in the main window has all changes in their order.
- The models can't be changed during an export or while the pages are printed. Closing the window cancels the export.

### Working with an AI assistant

The tools for [AI assistants](mcp.md) work while the window is open, so you can watch the changes. With *Follow Changes* in the toolbar the window goes to the first page that was changed, also for changes in the main window. It
doesn't while you are using it: during a drag, while a number that you typed isn't used yet, and until 5 seconds after the last click, key or turn of the wheel. Changes of the page setup don't belong to a page.

Pages of projects with very many pieces take a while. If a small picture on the left needs more than a second, the others only have their numbers. During many changes in a row, the window shows them up to three seconds later.

## Callouts

The box is below the model or on its right, whichever leaves more room for the model. Its steps are in rows. If the model gets at least 40 % larger by it, the pictures in the box get smaller, down to about half of the normal
size and never below 21 mm. 40 % of the width and height next to the box are always left for the model. If a step with callouts doesn't fit next to other steps, it gets a page of its own.

A submodel has pages of its own as before, and the window and the tools say why, if

- it has more than 6 steps,
- there isn't enough room on the page for the box, or for all boxes of the step. The last one is left out first.

There are no callouts in callouts: a submodel of a callout has pages of its own before the step. The number in the title is the number of submodels to build at that point: for a callout with two windows in a door that is built
three times, it's six. If a later step has the callout again, the box is drawn again.

## Moving items

Click *Move Items* to give the picture of a step, its number, its parts list or a callout another place. Drag the item to move it, or its edges and corners to change its size. It snaps to the margins and to the other items, unless
you hold Shift. Press Escape while dragging to cancel. *Reset Item* makes the place of the selected item automatic again, *Reset All Items* does it for the whole step.

- The place belongs to the room that the step has on its page. If the page setup changes, it moves along.
- The other items stay where they are, nothing makes room. If two items overlap, the window and the tools say which. The empty margin around the model in a picture doesn't count.
- An item can be in the margins at the top and the sides, but it stays 5 mm away from the edges of the paper, because most printers can't print there. It can't go below the room for the steps, where the number of the page and the
  name of the submodel are.
- The model, the number and the pictures in a callout get as large as fits. The parts list keeps the scale of the parts, and makes them smaller if it's too small, down to half of the size. If the contents still don't fit, the box
  is larger than it was made, which the window and the tools say too.
- The titles, page numbers and the lists of all parts can't be moved.

## Printing

*File > Print...*, the print preview and *Print...* in the instructions window print the same pages as in the PDF file. **This is different from versions up to 26.12**, which printed something else than the
instructions window showed:

- All steps, submodels, parts lists and the list of all parts are printed. Before, only the first step of each page was printed, without its parts.
- Pictures have up to 300 dots per inch, before it was the resolution of the screen.
- The size of the paper and the margins are the ones of the instructions, also as the suggestion in the print dialog. If the printer has other paper, the page is made smaller or larger to fit, in the middle.
- If several copies are not collated, all copies of the first page come first. It was the other way round.

*File > Export > HTML* and the export of images from the command line are as before.

## Files

The PDF file has the size of the pages. Texts can be searched and copied, the models are pictures with the resolution that you choose: 300 dpi is enough for printing, 150 dpi makes smaller files.

If LeoCAD is asked to end during an export, for example by the program that started it for an AI assistant, the export stops and leaves no files. If it's killed, a hidden folder with a name like `.leocad-a1B2c3` can stay next to
the pictures. The next export of pictures to the same place removes it, after a day if it's from another computer. If it has files that were there before the export, the next export of pictures moves them back to their places before it asks which files it can
replace, and the window or the tool says which. If there's another file at the place now, or the name isn't known, the file stays in the folder as `old-0` and so on, and you are told where it is each time. LeoCAD never deletes it.
The pictures next to a scene for POV-Ray are done the same way.

The same project gives the same pixels again on the same computer, with the same version of LeoCAD and Qt. The PDF file also has the time in it. Another graphics driver or another font changes some pixels. Qt 5 and Qt 6 place
texts a little differently and compress the pictures differently. With Qt before 5.13 the pictures in a PDF file are JPEG with small losses.

## What is saved in the model

The settings are lines that begin with `0 !LEOCAD INSTRUCTIONS`, see [building-steps.md](building-steps.md#instruction-data-in-files). In addition to what is written there:

- Only steps up to 10,000 can have data. Lines for later steps are ignored, with a warning when the file is opened or imported. The tools for AI assistants report it as well.
- The same goes for lines that make no sense, for example a place with a width of 99, a name that is too long, or a place for a callout that the step doesn't have.
- If a model gets fewer steps, the data of the others is kept as long as the project is open, so that undo brings it back. It isn't saved, and if new steps are added at the end instead, they get it.
- Lines with words that this version doesn't know are kept and saved again, up to 1000 for each model. So a file of a later version keeps them if it's edited with this one. There are two exceptions: words that it doesn't
  know inside of a `PAGE`, `SHOW` or `VIEW` line are not kept, and [suggested steps](building-steps.md#suggested-steps) remove the lines for steps that the model no longer has, and say so before. Versions up to 26.12 drop all of the lines.
- A mirrored copy of a submodel has the same data, and its views are mirrored too.

`STEP 4 CALLOUT window.ldr` shows this submodel as a callout in step 4. The name changes with the one of the submodel. If the submodel is deleted in the window, the line is removed too, with a message. Versions that don't know this line keep it.
A line for a submodel that the step doesn't use is kept and has no effect, the window and the tools say so.

`STEP 4 RECT PARTS_LIST 0.3 0 0.5 0.2` has the left and top side, width and height of an item, as parts of the room for step 4. The items are `STEP_IMAGE`, `STEP_NUMBER`, `PARTS_LIST` and `CALLOUT`, which has the name of the
submodel at the end.

## Limits

- Pages from 20 to 2000 mm, up to 10 by 10 steps on each.
- 72 to 600 dpi. Pictures of a step have up to 64 million pixels, for larger ones the resolution is lower. PNG files have up to 128 million pixels.
- Up to 6 steps in a callout. There are no arrows from a callout to its place in the model.
- There are no arrows, cover pages or styles yet. New pieces that are behind others aren't seen: turn the step.
