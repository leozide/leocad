# Building steps

## Steps in files

The steps of a model are saved as LDraw lines, so that other programs can read them:

- `0 STEP` ends a step. Many programs also write it after the last piece. LeoCAD keeps empty steps at the end of a file, but if the model gets fewer steps it only keeps one of them.
- `0 ROTSTEP ...` ends a step, too. Other programs write it instead of `0 STEP` if the step is shown from another side. Directly after a `0 STEP`, or before the first piece, it only has the
  rotation and doesn't end another step. **LeoCAD doesn't use the rotation**, but the line stays in the file as it is. Versions up to 26.09 don't read it as the end of a step, so files
  with this line have more steps now.
