# LeoCAD tests

Core tests run in one Qt Test executable, `leocad_tests`. These tests cover
object history, property-key comparisons, and the final animation key after
step insertion, removal, and key deletion, including 8,000 deterministic
randomized undo/redo and merge transitions.

The executable creates a `QCoreApplication`; it does not open windows or require
an OpenGL context, the parts library, or network access. It uses the same Qt
headers as the application, plus Qt Test, and supports Qt 5 and Qt 6.
The MCP tests connect to a server in the same process on a free loopback port, and
replace standard input and output with a queue.

## Build and run

From the repository root, with the intended Qt installation's `qmake` on PATH:

```sh
mkdir -p build/tests
cd build/tests
qmake ../../tests/tests.pro CONFIG+=release CONFIG-=debug
make -j
make check
```

On Windows, use the make tool for the selected Qt kit, such as `nmake`.

To list test functions or run one function directly:

```sh
./leocad_tests -functions
./leocad_tests HistoryStoresOnlyChangedObjects
```

On Windows, the executable is `leocad_tests.exe` and may be in `release/`.
`make check` handles the configured executable location.

To write both console output and a JUnit report:

```sh
make check TESTARGS="-o test-results.xml,junitxml -o -,txt"
```

## Add tests

1. Declare a named `void` function under `private slots` in `lc_tests.h`.
2. Define it in the relevant test source file as `void lcTests::FunctionName()`.
3. If adding a new source file, list it in `tests.pro`.

Use `QVERIFY`, `QCOMPARE`, or other Qt Test checks so assertions remain active in
release builds and failures identify the function and source line. Each test
must create its own state. Use temporary directories for writable fixtures and
fixed seeds for randomized tests; include the seed and iteration in failures.
Tests should call production code directly.

Application-level tests needing more source files should declare those sources
and dependencies in `tests.pro`; shared source lists can move into `.pri` files
when needed. Keep application startup and packaging out of the test target.

## GitHub CI

`.github/workflows/continuous.yml` builds and runs this target on Linux (Qt 5),
macOS (Qt 6), and Windows x64 (Qt 6 with MSVC 2022), on pull requests to `master`,
pushes to `master`, and manual runs. JUnit reports are uploaded as artifacts,
including on test failure. Adding a test does not require changing the workflow
or `main.cpp`.

The Windows job uses `nmake` and a single release configuration. To reproduce its
commands in an x64 MSVC developer command prompt with Qt on PATH:

```bat
mkdir build\tests
cd build\tests
qmake ..\..\tests\tests.pro -spec win32-msvc CONFIG+=release CONFIG-=debug CONFIG-=debug_and_release
nmake /NOLOGO
nmake /NOLOGO check "TESTARGS=-o test-results.xml,junitxml -o -,txt"
```

## MCP process test

`mcp_stdio_test.py` starts a LeoCAD executable with `--mcp-stdio` and `--mcp-http`,
and checks what it reads and writes: message framing, the exit when standard
input is closed, that LeoCAD doesn't contact other computers, unsaved changes, signals and recovery files, forwarding to a running
instance, the token file, programs that took the port of LeoCAD, servers that aren't LeoCAD or don't answer, and that
standard output only has MCP messages. One test takes about 30 seconds because it
waits for an instance that doesn't answer. It isn't part of `make check` because it
requires the application to be built. It needs Python 3 and no other packages, uses
an isolated configuration and works without a display:

```sh
tests/mcp_stdio_test.py build/release/leocad
tests/mcp_stdio_test.py build/release/leocad --library library.bin -v StdioTest.test_proxy
```

It also tests that `--mcp`, the server without a window for builds with Python, never starts this one. That server has its own test, `python_mcp.py`,
see [python-mcp.md](../docs/python-mcp.md).

The tests of the MCP tools are in `lc_mcpcommands_test.cpp` and `lc_mcplarge_test.cpp`, which are part of the
model instance integration test. One of them fails if a tool is missing from
`docs/mcp.md`. `lc_mcpbusy_test.cpp` tests the tools while the user is in the middle of something, and `lc_mcplongtools_test.cpp` the ones that go on in the background.

`mcp_tools_test.py` tests the scripts in `tools/mcp` without LeoCAD. The tests
of `voxels2mpd.py` are skipped if numpy isn't installed.

## Window tests

`mcp_window_test.py` starts LeoCAD with an X server of its own and software OpenGL, and uses its window and its MCP server. It needs `xvfb-run`, the X11 and XTest libraries and a parts library:

```sh
python3 tests/mcp_window_test.py build/release/leocad --library library.bin
```

## Order of the pieces

`lc_mirror_test.cpp` has the tests for copies and mirror images of pieces, and `lc_testlibrary.cpp` creates
parts libraries for tests that need parts of their own.

`lc_problems_test.cpp` tests that a model can be checked for problems on another
thread, and that the problems are shown in the window.

`lc_connectionplacement_test.cpp` tests seating pieces at the connections of other ones.
The first tests pin where parts snap to with the mouse, so that changes of the placement
code can be noticed. `PlacementLibrary` does it with real parts if `LEOCAD_TEST_LIBRARY`
is the path of a parts library, and writes the place of each part to the file in
`LEOCAD_TEST_PLACEMENT_RESULTS`, which can be compared with the one of another version.
`JointLibrary` tests with the same library that hinges, clips, pins and balls fit into each
other at the angles where they are used, and not if they are folded too far.

`lc_exchange_test.cpp` tests the exchange with BrickLink and other programs.
`BrickLinkLibrary` writes the numbers of all parts and colors of the library in `LEOCAD_TEST_LIBRARY`
to the file in `LEOCAD_TEST_BRICKLINK_RESULTS`, to compare them with the ones of another version.
`StudioSamples` opens all BrickLink Studio files in the folder `LEOCAD_TEST_STUDIO_FILES` with the
parts library in `LEOCAD_TEST_LIBRARY`, and writes what it found to the log.
`KeywordsLibrary` counts the parts of the same library that have numbers of other catalogs.

`lc_renderdialog_test.cpp` tests how the render dialogs start POV-Ray and Blender and what they do with the result. Neither has to be
installed: the tests write a shell script that is started instead and remembers its arguments. They only run on Linux, and don't
show how a real renderer reads the arguments.

`lc_povray_test.cpp` tests the scene that LeoCAD writes for POV-Ray by reading its text, so it doesn't say how the picture looks. To
see what a change of the code does to other scenes, run `PovSceneReference` before and after it, with a folder of models in
`LEOCAD_TEST_POV_MODELS` and one for the scenes in `LEOCAD_TEST_POV_SCENES`.

`lc_pieceorder_test.cpp` is also part of the model instance integration test. It pins
the order of the pieces in a model, in the timeline and in saved files after every
operation that adds, moves or removes pieces, with undo and redo, and compares 6,000
random changes with a simple model of the rules.

`lc_steps_test.cpp` tests the building steps of a model and what is saved for them, and `lc_stepsuggestion_test.cpp` the steps
that LeoCAD suggests. `lc_instructionsdata_test.cpp` tests the lines for the building instructions,
and `lc_instructions_test.cpp` and `lc_instructionspages_test.cpp` their pages, files and window, `lc_instructionswindow_test.cpp` the window while the models change, and `lc_mcpinstructions_test.cpp` the MCP tools for them. `PagesPdfTools` checks a PDF file
with `pdfinfo` and `pdftotext` if they are installed and `LEOCAD_TEST_PDF_TOOLS` is set. The tests with pictures of parts lists and pages also use the folder in `LEOCAD_TEST_RENDER_REFERENCE`, see below.

`InstructionsWindowStress` uses the instructions window and the MCP tools in a random order. After a quiet moment the window has to show the same as a new one, and at the end the file has to be the same as after the same changes
without the window. It takes 300 steps, `LEOCAD_TEST_WINDOW_STEPS` sets another number and `LEOCAD_TEST_WINDOW_SEED` another order.

## Model instance integration test

`model_instances.pro` builds a separate Qt Test executable using the application
sources and resources, with its own entry point. It creates temporary models and
an in-memory parts library; it requires no installed LDraw library, network
access, or OpenGL rendering. It checks repeated and nested instances, step
visibility, animated transforms, highlighting, clicks, box selection, shared
edits, undo/redo, and tab switching. Camera and light checks cover visibility,
in-place picking, box selection, the Select Objects dialog, selection
preservation, creation, and undo/redo. Every scene build checks that rendering
leaves editing state and cached matrices unchanged, including when caches hold
a different step from the one being rendered.

```sh
mkdir -p build/model-instance-tests
cd build/model-instance-tests
qmake ../../tests/model_instances.pro
make -j
QT_QPA_PLATFORM=offscreen make check
```

Use the make tool and executable location provided by the selected Qt kit.
GitHub CI builds and runs both targets on Linux, macOS, and Windows. Integration
JUnit reports are included in each platform's test-results artifact. Because
this target inherits the application's output directory, `make check` runs it
from `build/release` within the integration build directory, and its report is
written there.

The Linux job installs Mesa and Xvfb, uses Qt's `xcb` platform with
`LIBGL_ALWAYS_SOFTWARE=true`, and sets `LEOCAD_TEST_NATIVE_INTERFACE=1` to include
the OpenGL interface-drawing test. It logs `glxinfo -B` before running the suite
under `xvfb-run`. macOS and Windows use `QT_QPA_PLATFORM=offscreen` and skip the
optional native OpenGL test.

The optional interface-drawing test needs a native display and OpenGL context.
Run the executable with `LEOCAD_TEST_NATIVE_INTERFACE=1` to check camera and all
four light types under translated and rotated in-place transforms. Without the
environment variable, this drawing test is skipped.
The MCP snapshot test and the test of the MCP options in the Preferences dialog
need the same variable.

The same environment variable enables translucent-thumbnail checks with single
and multisample framebuffers. These cover selected and hardcoded transparent
colors, light and dark palettes, tiled image readback, parts-list composition,
opaque solid and gradient backgrounds, and switching from custom backgrounds
with alpha to transparent or opaque rendering.

Native texture checks exercise source-over decal alpha in flat and lit shaders,
including framebuffer blending, and sample uploaded mipmaps to check alpha-aware
filtering for RGBA, RGB, and alpha-only textures, including one-pixel dimensions.

Color CLI tests check shared RGB/RGBA parsing with alpha last, optional # prefix, transparent,
all rendering-color aliases, and invalid input. Background CLI tests validate
RGB/RGBA syntax, output-format alpha support,
defaults, missing parameters, and duplicate/conflicting options without OpenGL.
The native render tests check that pictures of a small model with submodels change
with each edit, and are the same as the ones of a new project. To find out if a
change of the renderer has an effect on pictures, run them before and after it
with a folder in `LEOCAD_TEST_RENDER_REFERENCE`: the first run saves its pictures
there, and later ones fail if theirs are different. Use one folder for each
version of Qt.
Large projects are drawn in another way, see docs/large-models.md. The tests with
`RenderLargeModel` in their name draw the same small model both ways by changing the
number of pieces that makes a project large, compare the pictures, and check that
each edit is in the next picture.

The tests with `PartMirror` in their name find the mirror image of small parts that
they make. `PartMirrorLibrary` does it with real parts if `LEOCAD_TEST_LIBRARY` is
the path of a complete parts library, and also writes the result for all of its parts
to the file in `LEOCAD_TEST_MIRROR_RESULTS`, which takes some minutes.
`tools/mirror_twins.py` makes the table of the parts whose names don't say that they
belong together, `resources/mirror_twins.txt`.

The native gradient test checks premultiplied alpha, partial image tiles, PNG
round trips, and JPEG encoding through the CLI image-saving path.
Model image export also checks the shared background configuration for custom
solid and gradient alpha, transparent output, and opaque output.

The camera-context checks also cover active-model camera menus, live camera
projection and zoom undo ownership, translated/rotated camera projection,
world-space detachment across edit depths, camera deletion in multiple views,
and perspective/orthographic tab-layout restoration, including version 1 layouts.
POV-Ray checks verify light positions, targets, and area axes for all four light
types under nested instance transforms and for root-model export.

Mesh checks reject section-count overflow and malformed cached draw ranges,
primitive counts, and vertex indices with both 16-bit and 32-bit index buffers.

Train-track checks cover connection groups, sleeper compatibility, endpoint
position and orientation, visibility across steps, selected-piece exclusion,
and insertion at an explicitly clicked endpoint or the focused endpoint.
Drag checks cover the nearest compatible pair of endpoints within the snap
radius, occupied endpoints, rotated models, selection assemblies, exact
placement and snap release, and dragging with the cursor over empty space,
including undo/redo.
Viewport drags preserve the grab offset and track height, and check endpoints
before coarse grid snapping. Sleeper tests cover 4.5V and 12V insertion, drag
previews, accepting/cancelling a drag, releasing a snap, and undo/redo of the
movement and automatically added sleeper together.
Perspective and orthographic side-view drags exercise a stable drag plane and
check preview visibility after deleting a hovered piece without moving the mouse.
Delete/undo/reselect checks start another drag without moving the mouse, with
heap reuse, to verify that button-down picking replaces stale hover pointers.
Body drags clear connection focus before transforming the piece. Close-view
perspective tests verify that the clicked surface point stays under the cursor.
Screen-space snapping uses a 12-logical-pixel radius between projected endpoints.
Selection checks click and release a track before its first redraw, verify
connection-cache bounds, and refresh occupancy after geometry visibility changes.
Checks cover perspective/orthographic zoom, 1x/2x device scales, mismatched track
planes and heights, edge-on depth ambiguity, and endpoints outside the camera's
near/far clipping planes or behind the camera.

Security checks exercise long LGEO color-table tokens and reject unsafe add-on
archive paths, archived and existing symlinks, corrupt checksums, and truncated
entries. ZIP checks cover both stored and deflated entries, including deliberate
prefix reads. Run file-watcher checks with filesystem notifications available;
a sandbox that blocks those notifications can cause timeouts. Native rendering
checks can run separately from the offscreen suite to avoid interactive dialogs.

TEXMAP checks cover preferred/fallback branch selection, nested scopes, NEXT,
missing and corrupt textures, exhausted upload retries, and cached primitive
includes while preserving the shared textured geometry. Include checks also
reject cycles through nested TEXMAP blocks and allow repeated sibling includes.

Asset-loader checks join workers without processing UI events, then hide the part
sources to verify that every queued build has completed before publication. They
also exercise pause/resume, cancellation, shutdown, and deferred settlement through
public loader interfaces.
Consumer-release checks hold workers busy to verify cancellation of prepared jobs.
Main-window checks verify update coalescing and synchronous readiness
independent of the UI timer and deferred notifications.
