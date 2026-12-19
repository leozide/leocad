# Reading the current LeoCAD document

In a Python-enabled build, the embedded interpreter exposes the current
document through the built-in `leocad` module. Step 4 provides read access.
The integration test runs the [example](../resources/python/list_models.py)
inside LeoCAD. The console and script menu are planned for step 6.

```python
from leocad import File

document = File.current()
if document is not None:
    models = document.models
    for model in models:
        print(model.name, model.current_step, model == document.active_model)
```

| Member | Result |
| --- | --- |
| `File.current()` | The window's current file, or `None` if there is no project |
| `file.path` | Native project filename including the path, or `None` for an untitled project |
| `file.title` | Display title from the project |
| `file.modified` | Whether the project or any model has unsaved changes |
| `file.models` | A tuple of `Model` handles in project order |
| `file.main_model` | First model in project order, or `None` when empty |
| `file.active_model` | Selected project model, or `None` when absent |
| `model.name` | Filename shown in the model list |
| `model.current_step` | Current editing step of that model |

## Keeping handles between commands

The tuple captures membership and order when read. Each handle reads live
properties. Renaming a model changes its name in an old tuple. Reordering
models only changes the order of a newly requested tuple.

Use `==` and `in` to compare handles. Repeated lookups can return distinct
Python wrappers for the same native object. Handles are unhashable.
Identity comparisons remain valid after removal and never dereference a
deleted object. A replacement with the same name has a new identity.

Python cannot construct these objects or keep a project or model alive.
Reading a property after removal raises `leocad.InvalidHandleError`, a
subclass of `leocad.Error`. Reloading models into the same project leaves
the file handle valid and invalidates the old models. Replacing the project
invalidates both. Call `File.current()` again to get the new document.
Use the API on the application thread during execution. Calls from worker
threads raise `RuntimeError`.

The [type stub](../resources/python/leocad.pyi) describes the available API.
Scene collections, file operations and editing are planned for later steps.

## Integration tests

[Prepare Python](python-dependencies.md) for the Qt kit first. From the
repository root on macOS or Linux, run the following commands with the
intended `qmake` on PATH and a local parts library at `library.bin`.

```sh
mkdir -p build/python-bindings
(cd build/python-bindings && qmake ../../leocad.pro CONFIG+=python CONFIG+=python_bindings_test CONFIG+=release && make -j6)
testbin=build/python-bindings/build/release/leocad_python_bindings_test
QT_QPA_PLATFORM=offscreen "$testbin" library.bin
"$testbin" library.bin --gui
```

On Windows use the corresponding MSVC build tool and executable with the
prepared Python DLLs available. The default run checks a reload into the
same project before any explicit model selection. The GUI run requires
OpenGL and exercises step changes, rename, reorder and removal of the
selected model through the model-list dialog. Both runs compare example
output with native getters, keep handles across commands and replace the
project. The standalone embedding target checks the runtime independently
and does not link the document classes.
