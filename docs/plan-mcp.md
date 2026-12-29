# Plan: built-in MCP server for LeoCAD

## Context

GlowBricks (`/home/tranmh/work/GlowBricks`, Node/TypeScript, work in progress) lets Claude do everything its
browser page can do through an MCP server. LeoCAD should get the same kind of feature, stand-alone: no code
or runtime shared with GlowBricks, no Node. GlowBricks is only the model for the design; it is not touched.

Decisions taken with the user:

- **Where:** inside the `leocad` binary, C++/Qt. Claude edits the live open model, the user watches it in the
  window, undo/redo is shared.
- **Transport:** HTTP endpoint in the running app plus `--mcp-stdio`, which forwards to a running LeoCAD.
- **Scope v1:** model building core (about 20 tools). Connection-aware "attach to stud" placement is left for later.
- **Who does what:** plan with Fable (this file), code with Opus, review with Fable, fix findings with Opus.

Ideas taken over from GlowBricks (`src/server/mcp.ts`, `commands.ts`, `engine/api-doc.ts`): one command table
that is the only tool surface; arguments checked in one place; batched ops applied all or none; one undo step
per call; instructions with the most important things first; tool annotations (`readOnlyHint`,
`destructiveHint`); a snapshot tool that returns an image so the model can check its own work.

## Status and what happens next (read this first)

**Renamed on 2026-12-29:** the option `--mcp`, which starts the HTTP server in the window, is `--mcp-http` now, because upstream LeoCAD uses `--mcp`
for a server of its own (headless, only in builds with Python). `--mcp-stdio` and `--mcp-port` are the same. The text below still has the old name
where it tells what was planned or done.

Branch `mcp-server` in `/home/tranmh/work/leocad`. The sections further down are the original design; they
are kept as reference and are already carried out unless listed as open here.

**Phase 1 is done and committed** (2026-12-25/26): coding steps 1-4, review by three Fable reviewers, fix
pass (A1-A7, B1-B12, C1-C5), re-check by two Fable reviewers, second fix round (R1-R9), and the split of
the command file into eight files. Final runs, Qt 5.15 and Qt 6.10 alike: unit 236 passed; integration 619
passed offscreen (9 skipped, native only) and 628 native; process test 22 of 22 offscreen and under xvfb with
the full library. Fable re-ran unit and process tests before the commit.

Open from phase 1: a real MCP client has never talked to it (step 3, waits for the user); a plain mouse
press held still over a window of another program frees the busy guard after 10 s; translations (`.ts`) not updated, on
purpose; Windows, macOS and Qt 5.9 never built.

**Phase 2 is done and committed** (2026-12-26; 31 commits after the plan commit, HEAD 5bdcc083): benchmark,
piece container `lcPieceList` with binary search and id map (flat 200,000 pieces open in 7.4 s, was 90 s),
`import_models`, `tools/mcp/mpd_import.py`, `check_model` (core classes `lcModelCheck`, `lcConnectionGraph`,
`lcBoxGrid`), `tools/mcp/voxels2mpd.py`, `tools/mcp/grid_check.py`, snapshot option for edge lines, two
reviews and their fixes. Final runs, Qt 5 and Qt 6 alike: unit 236; integration 710 offscreen (10 skipped)
and 720 native; process 22 of 22; tools 22 of 22.

Acceptance runs (numbers in `tools/mcp/README.md`, pictures in `build/frankfurt/results`):
- Sydney: 1,250,000 pieces in, saved, reopened, both Qt versions.
- **Frankfurt: 10,000,000 pieces in 5,107 models**, in over MCP in about 4 minutes, saved (479 MB), reopened
  with the same count, both Qt versions; part lines identical to the export; 0 overlaps; one field read
  back by GlowBricks without loss; pictures in full colour with the edge option.
- Not met there: shown in acceptable time. With software OpenGL a frame of 10 M pieces took over a minute, and about 16 minutes from open until
  LeoCAD answered. **Done since then**, see [large-models.md](large-models.md): a frame of the park takes 0.6 to 1.1 s with software OpenGL
  and 0.06 to 0.4 s on a graphics card, and LeoCAD answers 4 s after opening it. Projects with 50,000 pieces in one model without submodels are still drawn piece by piece.
- Weak spot: the connection data has nothing for the underside of most plates, so `check_model` reports
  "hold not checked" for most pieces of a plate model; the grid check script covers that gap.

Open small finds: `get_snapshot` has no limit for huge part counts; chains of external files load recursively; selection of thousands of
pieces and `RemoveEmptyGroups` are slow (timeline update, groups times pieces).

**Correction (2026-12-26, found by the package A design step):** the weak spot above was a missing file,
not missing data. `build/library/` had no `shadow.bin` (LDCad Shadow Library, built by
`tools/setup/prepare_libraries.py`, shipped in the release packages), so LeoCAD fell back to a small built-in
connection set. With it, plain parts with studs but no underside data drop from 2776 to 392. The file is in
`build/library/` now (after the renderer benchmarks, which ran without it). Checked again with it: all 1,250,000 parts of
Sydney are held, and all 9,988,290 of the town of Frankfurt; the 11,710 parts of its vehicles are loose, and no part is
left whose hold can't be checked. Numbers in [tools/mcp/README.md](../tools/mcp/README.md#with-the-connection-library).

**Renderer for large models: done** (user: "go ahead", 2026-12-26), commits 2fd92e4c..14737715, see
[large-models.md](large-models.md); under review by Fable.

**Now: phase 3, package A.** Its design is in `build/designA/package-a.md` (19 commits planned). Decisions
taken by Fable on the design's open points: mirror op takes `axis` and `center` like the other ops; parts
that cannot be mirrored are placed in the best rotation and listed; an asymmetric submodel gets a mirrored
copy; highlight off by default with an automatic limit that is measured first; `attach` uses the best
position and returns the alternatives; the change to mouse insertion of hinges and balls comes last and
only after review of the solver work.

Commits 1-12 of the design are done, c1a62e2c..1b66b04a: the notice about the connection library, mirroring
(`mirror` op and *Piece > Mirror*), and problems in the window (*View > Highlight Problems* and the *Problems*
panel, checked in the background for up to 500,000 parts), see [building-aids.md](building-aids.md). The findings of
the renderer review are fixed in the same range, and the findings of their own review in 0bfa1b69..a5a8577c.

Commits 13-19 are done, 817c0747..849bedcf: tests that pin where the mouse snaps, the seating code shared by the mouse and MCP (`lcConnectionSeating`,
`lcConnectionPlacement`), `list_connectors` and `attach`, *Piece > Pivot Point to Connection*, and new hinges and balls that snap to the other half under the mouse. In 76,400 places with real parts nothing changed for
studs, pins, axles and clips. Two bugs were found and fixed on the way: a second beam didn't fit on a pin (cb7913a4), and the axes of a turned
pivot point were wrong (2afb1d63). The findings of the review are fixed in 052cd35a..7c5e1253: `attach` says which pieces lose their connection, submodels land on
top of the target, balls turn in any direction, and `check_model` finds pieces that are turned into each other. **Package A is done.**

**Package B: commits 1-11 of its design are done** (`build/designB/package-b.md`), e45d8720..330fc45d: the BrickLink export with the numbers of the
parts library, a check before it, `find_sets` without network, a safer ZIP reader, and the import of BrickLink Studio files, encrypted ones
included (decision of the user, 2026-12-26). See [exchange.md](exchange.md) for users and step 9 of [progress-mcp.md](progress-mcp.md) for numbers. Open:

- Review of these commits.
- **Commits 12-15** (which sets contain an ordinary part, colors that a part was never made in) need the data of Rebrickable. A person has to read
  its terms of use first.
- Upload one exported Wanted List to BrickLink by hand. Nobody here knows which numbers BrickLink accepts.
- Compare one model in Studio itself and in LeoCAD. The import was tried on 15 real files, but only compared with the pictures in them.
- `.io` files are only read. There is no export, Studio can import LDraw files.

**Package C, stage 1: done** (`build/designC/package-c.md`), 58b626b3 and later: empty steps and hidden cameras in saved files, `ROTSTEP`, *Piece > Suggest Steps...* and `suggest_steps`, and saved data per step.
See [building-steps.md](building-steps.md) for users and step 10 of [progress-mcp.md](progress-mcp.md) for numbers. Decisions taken by the planner on the design's open points:

1. The order of the design: first steps, then pages (layout, PDF and PNG, MCP tools for pages), then callouts.
2. LeoCAD's own `0 !LEOCAD INSTRUCTIONS` lines with step numbers. A model without such data is saved byte for byte as before.
3. `0 ROTSTEP` ends a step. Its angles are kept in the file, but not used, because their meaning couldn't be checked.
4. The instructions window stays modal. (Changed on 2026-12-28, see below.)
5. No import of the page layout from Studio.

**Package C, stage 2: done**, b5346296 and later: pages that fit the model, submodel titles, parts lists, one renderer for the window, printing, PDF and PNG, the new window with undo, and four MCP tools. See
[instructions.md](instructions.md) for users and step 11 of [progress-mcp.md](progress-mcp.md) for numbers.

**Package C, stage 3: done**, 12adc651 and later: the findings of the review of stage 2, callouts, and items that can be moved, in the window and over MCP. See the last entry of package C in [progress-mcp.md](progress-mcp.md).
What is different from the design: MCP has the ops `callout`, `move_item` and `reset_items` instead of the list `callouts` in the op `step`, so that a submodel can be set for all steps with one op.

Next: review of stage 3. Stage 4 (arrows, cover page, styles) only if somebody asks for it. Larger things that were found and not done:

- The HTML export still has its own code for steps and pictures.
- `lcModel` still draws parts lists for the HTML export in another way than the new pages.

**Package D: repair and part designer done**, the renderer waits for the user. The old render dialogs and the scene for POV-Ray are repaired (step 12 of [progress-mcp.md](progress-mcp.md)), and pictures can be put on parts in the window and over MCP,
see [decorate.md](decorate.md) for users and step 14 of [progress-mcp.md](progress-mcp.md). Reviewed and fixed. The user has to decide:

1. If LeoCAD gets a ray tracer of its own, as the design suggests, or only uses POV-Ray and Blender. The MCP tool `render` depends on this.
2. If POV-Ray and Blender may be installed here, to try the scenes and the dialogs with the real programs.

Later, if somebody asks for it: pictures of parts from Studio files, stickers as parts of their own, more than one picture on a part, and curved faces.

`shadow.bin` has no data for the lower side of the wings 43722a/b and 43723a/b, so they are "not checked": it has `s/43722s01.dat`, but
the library renamed this file to `s/43722as01.dat` and added `s/43722bs01.dat`.

**Fewer refusals of the MCP tools** (user, 2026-12-27: "implement everything, which stops mcp like modal"). The design is in `build/designE/mcp-blockers.md`:

| Stage | Content | State |
|---|---|---|
| 1 | reading tools at any time, errors that name the window, `state` in `get_project`, fields, mouse, questions that aren't modal, proxy | done, step 16 of [progress-mcp.md](progress-mcp.md) |
| 2 | an instructions window that isn't modal and follows changes of the models | done, step 17 |
| 3 | changing tools while About, Updates, Find Sets, Preferences, Render or the BrickLink check are open | done, step 16 of [progress-mcp.md](progress-mcp.md) |
| 4 | exports of the instructions, large checks and imports that don't stop the window and other clients | done, step 18; reading a file still blocks the window, but not `ping` and `get_project` |

All four stages were tried in the running program by a reviewer ("review 13"). Its findings are fixed, a crash after *Save As...* in the question about a changed file among them, see step 22 of [progress-mcp.md](progress-mcp.md).
A rule for new questions that don't block: use `lcMainWindow::ShowQuestion()`, and don't open a dialog from a signal of a window that is being closed.

**Upstream master is merged**, 26.12 and what followed until 51d79654 (user: "bring those commits in as well, so that we are ready to create a PR"), see steps 19, 20, 23 and 26 of [progress-mcp.md](progress-mcp.md). What is new for the decisions above: LeoCAD can also start
eyesight-ng, another renderer for LDraw files, which makes a renderer of our own less useful, and can be built with Python for the user. **No tool runs Python**, that stays so. Before a pull request, the additions to the file format have to be approved by upstream, and the fork's own notes have to go. Nobody has contacted upstream.

**Review 14 is done**, the first one after both merges of upstream. It found nothing that the merges broke, and its findings are fixed, see *Review 14 and its fixes* in [progress-mcp.md](progress-mcp.md): limits for submodels, the same refusals in
all tools, links and folders of pictures, and files with many colors or drawn parts.

**Review 15 is done**, a re-check after the third merge, and its findings are fixed, see *Review 15 and its fixes* in [progress-mcp.md](progress-mcp.md): small files with very many submodels in one place, signals while a dialog of the system is open, descriptions that begin like
a command, the same rules for broken lines, and connections to a server without a token. The mark `//` before such a description is one of the additions to the file format that upstream has to approve.

**Review 16 is done**, of the limit for what a picture costs, and its findings are fixed, see *Review 16 and its fixes* in [progress-mcp.md](progress-mcp.md): only copies that can't be told apart are left out, the window and `get_snapshot` say how many pieces are missing, the limit is also for the model that is edited,
clicks are fast in such models, and exports say why there is no image.

**Upstream has an MCP server of its own** since 51d79654, without a window and only in builds with Python. Decided by the user: it keeps the option `--mcp`, and both servers stay for now. What becomes of them has to be decided before a pull request,
the comparison is in *Upstream's MCP server and ours* in [progress-mcp.md](progress-mcp.md#upstreams-mcp-server-and-ours).

### Next steps, in order

1. **Finish the fix pass (Opus).** Its own list is in
   `/home/tranmh/.claude/plans/currenlty-there-are-changes-stateful-engelbart-agent-a63a80081679f26bb.md`:
   - Docs are now wrong in places: `docs/mcp.md` (stdio and proxy behaviour, unsaved changes and recovery,
     limits, security section with the generated token and the runtime file, troubleshooting),
     `docs/leocad.1`, `tests/README.md`, `GetInstructions()`.
   - B9 `.mcp.json` path note; C2 code comment on ids above 2^53; C4 translation entries (only if `lupdate`
     on a copy touches nothing but the new strings); C5 `SaveDialogSuffix` flake, at most 30 minutes, test only.
   - Rebuild `build/qt5/tests` and `build/qt5/model-instance-tests` first: their binaries were last built from
     deliberately broken sources (mutation checks); the sources are restored.
   - All five runs for both Qt versions: unit, integration offscreen, integration native, process offscreen,
     process under xvfb. The full integration suite has not run since the fixes.
   - Remove the worktree `/tmp/claude-1000/s/400638483726/scratchpad/fix/base` (`git worktree remove`, `prune`).
1b. **Split `common/lc_mcpcommands.cpp`** (Opus; first use of the refactoring rule below): its tests exist
   and pass, so move the handlers into files by tool group without changing behaviour; own commit later.
2. **Re-check (Fable).** Each of A1-A7 and B1-B12 against the final binaries with the reviewers' original
   requests, plus a read of the new `common/lc_mcpruntime.*` and the signal handling, which no reviewer has
   seen. Anything found goes back to Opus once.
3. **Try it with a real client.** Nothing but curl and test scripts has talked to it so far. The user
   connects Claude Code (stdio via `.mcp.json`, or `claude mcp add --transport http ...`) and builds something
   small. I register nothing in the user's Claude configuration myself.
4. **Commit the MCP work** on branch `mcp-server` (the user asked for it; no push): a few commits that each
   build and pass on their own: core API additions (`lc_model`, `project`, `lc_mainwindow`, colours) with
   their tests; protocol + tools; HTTP transport; stdio transport + runtime file + recovery; preferences,
   status bar, docs, `.mcp.json`. `build/` stays ignored.
5. **Phase 2** as described below: Sydney first as the smaller full-size run, then Frankfurt, which the
   user has released. Committed per item.
6. **Phase 3: close the gap to Stud.io**, on top of MCP, see the section of that name. Committed per package.

### Standing rule: refactor what is in the way (user, 2026-12-25)

"If you detect not maintainable code which needs to be refactored: test first, refactor and go ahead. There
are God classes and other bad stuff in this more than 20 years old code." This holds for every step from
here on, phases 2 and 3 included, and every coding and fixing agent gets it in its brief.

Measured today: `common/lc_model.cpp` 6685 lines with about 200 methods on `lcModel` and 174 uses of the
global `gMainWindow` (the model drives the window directly, which is why editing needs a window even in
tests); `project.cpp` 4427; `lc_mainwindow.cpp` 4018; `lc_view.cpp` 3790; `lc_library.cpp` 2667; the test file
`tests/lc_modelinstance_test.cpp` 7997. **Our own `common/lc_mcpcommands.cpp` is already 2587 lines**: the
same disease, made in this session, and it is the first to be split (by tool group: parts and colours,
project and files, model reading, editing, steps and history, snapshot and export; shared helpers apart).

How it is done, so that it speeds the work up and does not sink it:

1. **Trigger:** the code that the current step must change or build on is hard to change safely: a function
   too long to reason about, a class that does unrelated jobs, hidden coupling through globals, copy and
   paste. Not a trigger: code that is merely ugly but out of the way.
2. **Test first.** Before any change, characterization tests that pin what the code does today, also where
   that looks odd. They must pass on the unchanged code under Qt 5 and Qt 6 and are committed first.
3. **Refactor without changing behaviour**, in small steps, each building and passing. Typical moves: take a
   cohesive group of methods and their data out of a God class into a class of its own (candidates as they
   come up: piece container with ordering and id map out of `lcModel`, needed by phase 2 item 1a; history and
   undo; selection; connection graph and collision analysis, needed by package A; step data, needed by
   package C); replace direct `gMainWindow` calls from the model by signals or an interface that the window
   implements, so that the core runs and is tested without a window; split oversized test files by topic.
4. **Own commits**, never mixed with a feature or a fix: `Test ...` then `Refactor ...`, each naming what
   moved where. A reviewer must be able to see that a refactoring commit changes no behaviour.
5. **Bounded.** A refactoring serves the step at hand. If it would touch more than the area that step
   needs, or turns out larger than the feature it serves, the agent stops, writes down what it found and
   proposes it as a step of its own; Fable decides and tells the user. A list of such finds is kept at the
   end of this file ("Refactoring backlog") so that nothing is lost and nothing is done blind.
6. **Reviewed like any change** (Fable), with one extra question: is behaviour really unchanged, including
   save file bytes, undo steps, and what the user sees.
7. Bug found on the way: a failing test, then the fix, as its own commit; not folded into the refactoring.

After leaving plan mode, save this rule as a feedback memory for this project, so that later sessions
follow it without being told again.

### Decisions taken during the work that the user has not confirmed

- `--mcp-stdio` generates a random token and keeps it in a file only the user can read; later
  `--mcp-stdio` instances find the running LeoCAD through that file.
- When the client ends with unsaved changes, LeoCAD writes a recovery copy (newest 5 kept) and asks at the
  next normal start: Open / Discard / Cancel.
- Steps are capped at 10000 in the tools; the timeline shows at most 10000.
- Direct colours are saved as `0x2RRGGBB` (were decimal); unchanged models are still saved byte for byte.
- Model names cannot contain a path; `put_model` refuses `!TEXMAP` lines unless the model already had them.
- Tool input can only refer to library parts and models of the project, never to files next to the project.

### Not verified at all

Windows and macOS (never compiled; includes the stdio, signal and runtime-file code), Qt 5.9 (only avoided
newer API by reading), a real GPU, a real MCP client, models above 1 million pieces.

## Tool chain on this machine

Checked on 2026-12-25: both Qt versions are installed with every module the project uses (widgets, opengl,
openglwidgets, network, xml, concurrent, printsupport, testlib), plus `lrelease`, OpenGL headers, `xvfb` and `gdb`.

- Qt 5.15.18: `qmake` (`/usr/lib/qt5/bin/qmake`)
- Qt 6.10.2: `qmake6` (`/usr/lib/qt6/bin/qmake6`)

Still missing, not blocking: the full parts library `library.bin` (download `Library-26.08.zip` from the
upstream v26.09 release as CI does, into the scratchpad or `build/`, pass `-l`; tests use the built-in
library) and `ccache` (optional).

**Everything is built and tested with both Qt versions**, in separate shadow build trees so they never mix:
`build/qt5/{app,tests,model-instance-tests}` with `qmake`, `build/qt6/{...}` with `qmake6`. The new code must
compile without warnings in both and may only use API that exists in Qt 5.9 through 6.10 (no QHttpServer, no
`QString::SkipEmptyParts` vs `Qt::SkipEmptyParts` slips, `QRegularExpression` not `QRegExp`, `QJsonDocument`
only; where the two differ, `#if QT_VERSION` as the code base already does).

## Design

### New files (all in `common/`, added to `SOURCES`/`HEADERS` in `leocad.pro`)

| File | Content |
|---|---|
| `lc_mcpprotocol.h/.cpp` | JSON-RPC 2.0 + MCP, transport independent: `QJsonObject HandleMessage(const QJsonObject&)`. Methods `initialize` (protocol version negotiation, `capabilities: {tools: {}}`, `instructions`), `notifications/initialized`, `ping`, `tools/list`, `tools/call`. Errors as JSON-RPC errors; tool failures as `isError: true` results. No Qt Widgets, so that it can be unit tested. |
| `lc_mcpcommands.h/.cpp` | The command table: name, title, description, JSON Schema (written as `QJsonObject` literals), `mutates`, handler. A small validator checks required fields and types against the schema before the handler runs. Handlers call the existing application API on the GUI thread. Result: `{ok, text, images[], data}`. |
| `lc_mcpserver.h/.cpp` | `lcMcpHttpServer`: `QTcpServer` on 127.0.0.1 with a minimal HTTP/1.1 parser (Qt 5.9 has no QHttpServer). Streamable HTTP in its simple form: `POST /mcp` answers with `application/json`; `GET /mcp` answers 405 (no server-initiated stream); `DELETE /mcp` ends the session. `Mcp-Session-Id` issued at `initialize`. |
| `lc_mcpstdio.h/.cpp` | `lcMcpStdio`: a reader thread on stdin (works on Windows too, where `QSocketNotifier` does not), newline-delimited JSON, handed to the GUI thread by a queued signal; answers on stdout. Proxy mode: forwards each line as `POST /mcp` to a running instance with `QNetworkAccessManager`. |

### Changes to existing files

- `common/lc_commandline.h/.cpp`: new options `--mcp` (HTTP endpoint on for this run), `--mcp-port <n>`
  (default 3845; GlowBricks uses 3841), `--mcp-stdio`. Add them to the help text and `docs/leocad.1`. They are not
  export requests, so `HasExportRequest()` stays as it is and the window opens.
- `common/lc_application.h/.cpp`: `lcApplication` owns the server objects; start them at the end of
  `Initialize()` when the mode is `ShowWindow`, stop them in `Shutdown()`. With `--mcp-stdio`, **nothing but
  MCP may go to stdout**: route the `StdOut` uses in `Initialize()` to stderr in that mode. If the port is held
  by another LeoCAD (probe with `initialize`), `--mcp-stdio` runs as proxy with no window
  (`lcStartupMode` gets a value for "run the event loop without a window", handled in `qt/qtmain.cpp`).
- `common/lc_profile.h/.cpp`: `LC_PROFILE_MCP_ENABLED` (default 0), `LC_PROFILE_MCP_PORT`, `LC_PROFILE_MCP_TOKEN`.
- `qt/lc_qpreferencesdialog.*`: a checkbox "Enable MCP server" and the port, in the General page.
- `common/lc_mainwindow.cpp`: show the MCP address in the status bar while the endpoint is on (small).
- `docs/mcp.md` (new) and a paragraph in `docs/README.md`: how to connect Claude (`claude mcp add ...` for both
  transports), the tool list, security notes. A `.mcp.json` at the repo root pointing to
  `build/release/leocad --mcp-stdio`.

### Security (as in GlowBricks, adapted)

- Off by default; on only by `--mcp`, `--mcp-stdio` or the preference.
- Binds to 127.0.0.1 only. Rejects requests whose `Host` is not `127.0.0.1`/`localhost`/`[::1]` with the
  right port and any `Origin` that is not local (DNS rebinding). Optional bearer token (`LEOCAD_MCP_TOKEN` or
  the profile key), compared in constant time.
- Limits: request body 4 MiB, header 16 KiB, 100 ops per call, snapshot at most 2048x2048, idle timeout.
- File tools take absolute paths, refuse to overwrite an existing file unless `overwrite: true`, and never
  show a dialog: every code path that the handlers use must return an error instead of opening a
  `QMessageBox` (e.g. use `RenderStepImageWithReadyAssets`, `Project::Load/Save`, not the `lcMainWindow`
  wrappers that ask questions). A modal dialog would block the server.
- Mutating tools are refused with a clear error while a modal dialog or a mouse tool drag is active.

### Tools (v1)

Pieces are addressed by `lcObject::GetId()` (`common/object.h:94`), which is stable across undo/redo.
Positions and rotations are given in **LDraw units and LDraw axes** (x right, y down, z back; 20 LDU per stud,
24 per brick, 8 per plate), since that is what the parts and every LDraw reference use; the handlers convert
with the existing LDraw-to-LeoCAD matrix helpers used by `lcModel::SaveLDraw`/`LoadLDraw`. Colours are LDraw
codes or names (`lcGetColorIndex`, `gColorList` in `common/lc_colors.h`).

| Tool | Reuses |
|---|---|
| `search_parts {query, category?, limit?}` | `lcPiecesLibrary::GetParts`, `GetCategoryEntries`, `GetPartId` (`common/lc_library.h`) |
| `get_part {part}`: size, description, bounding box in LDU | `lcPieceData::GetBoundingBox` |
| `list_colors {query?}` | `gColorList` |
| `get_project`: file, modified, models, active model, step | `Project` (`common/project.h`) |
| `new_project`, `open_project {path}`, `save_project {path?, overwrite?}` | `Project::Load/Save`, `lcApplication::SetProject` |
| `list_models`, `set_active_model {model}`, `add_model {name}` | `Project::GetModel/SetActiveModel/CreateNewModel` |
| `get_model {model?, step?}`: pieces with id, part, colour, position, rotation, step, group | `lcModel` piece list |
| `get_ldraw {model?}` / `put_model {name, ldraw, replace?}`: one model as LDraw text, for bulk work | `Project::SerializeModel`, `lcModel::LoadLDraw` |
| `edit_model {ops[]}`: `add`, `move`, `rotate`, `set` (colour, step, part), `remove`, `group`, `ungroup`; all or none | `lcModel::AddPiece(std::unique_ptr<lcPiece>, size_t)`, `SetObjectsProperty`, `SetPieceSteps`, `BeginHistorySequence`/`EndHistorySequence`/`RevertHistorySequence` |
| `select {pieces}` | `lcModel::SetSelectionAndFocusAction` |
| `set_step {step}`, `insert_step`, `remove_step` | `SetCurrentStep`, `InsertStepAction`, `RemoveStepAction` |
| `undo`, `redo` | `lcModel::UndoAction/RedoAction` |
| `get_parts_list {step?}` | `lcModel::GetPartsList` |
| `get_snapshot {width?, height?, step?, viewpoint?}`: PNG as MCP image content | `lcModel::RenderStepImageWithReadyAssets` (`common/lc_model.cpp:1460`) |
| `export {format: obj|dae|csv|pov|ldr, path, overwrite?}` | `Project::ExportWavefront/COLLADA/CSV/POVRay/ExportModel` |

`edit_model` runs inside one history sequence so that one call is one undo step, and reverts the sequence if
any op fails (`lcModel::CancelEdit`). Its answer lists the new piece ids and warnings (unknown
part replaced by a placeholder, piece outside a sane range). The server `instructions` text explains the
units, the axes, the routine (search parts, edit, look at the snapshot, correct) and gives one small example.

## Phase 2: park-style models (geometry at scale)

Goal: models made as in `GlowBricks/data/parks` (voxels -> plates and tiles -> nested sections, 1 to 10 million
bricks) can be generated for LeoCAD, loaded, checked and looked at. Not in scope: glow/effects, stories,
camera fly-throughs.

What the park pipeline does (`data/parks/rom`): Python makes `v.raw` + palette; `build.mjs` makes plates and
tiles, adds bridges until nothing is loose, cuts into builds of <= 2000 pieces nested in parents; `verify.mjs`
checks overlaps and hold; `import.mjs` sends whole documents over MCP.

Additions:

1. **Benchmark first** (`tools/mcp/bench.py`, new): writes synthetic MPDs of 100 k, 1 M and 10 M plates in
   submodels of 2000 and measures load time, memory, frame time and snapshot time of `leocad` under
   `xvfb-run`. The result decides the supported size and whether item 5 is needed. Report the numbers to the
   user before going on; do not promise 10 M in advance.
1a. **Own step: fast piece insertion and lookup by id** (core LeoCAD code, own tests, own review pass; right
   after the benchmark so that the numbers show before and after).
   - `lcModel::AddPiece(lcPiece*)` (`common/lc_model.cpp:3019`) walks the whole piece list to find the first
     piece of a later step, so loading is quadratic per model (2000 pieces: nothing; 186,000 flat: about 17
     billion comparisons; 10 M flat: does not finish). Replace the walk by a binary search on the step
     (`std::upper_bound`), which returns the same index as today **if the list is always sorted by step**.
     First audit every place that changes `mStepShow` or reorders `mPieces` (`SetPieceSteps`,
     `ShowSelectedPiecesEarlier/Later`, `InsertStep`/`RemoveStep`, history restore, paste, merge, group moves).
     If one can leave the list unsorted, either fix it or keep the old walk as the fallback when a cheap
     sortedness flag is not set. No hash table here: the question is one of order, not of membership.
   - A map from object id to piece per model (`std::unordered_map<lcObjectId, lcPiece*>`), kept in step with
     every add, remove and history restore, for the MCP tools that address pieces by id; today each op walks
     the list. A debug-build check compares the map against the list after each edit.
   - Tests: a randomized test (fixed seed) that inserts pieces with random steps through the old and the new
     code and compares the resulting order; the map after add/remove/undo/redo/paste/merge; load time of a
     flat 200,000 piece file before and after. Existing suites must stay green under Qt 5 and Qt 6.
   - The benchmark of item 1 is run again afterwards and also looks for other quadratic spots (save, undo
     snapshot, selection, `UpdatePieceData`); each one found is reported, not silently fixed.
2. **Bulk transfer by file:** `open_project {path}` and a new `import_models {path, replace?}` (merges the
   models of an `.mpd` into the open project via `Project::Merge`, `common/project.h:150`) read from disk, so
   the 4 MiB request limit stays. `get_model` gets `offset`/`limit` and a `summary: true` mode (counts per part
   and colour, bounding box, submodel tree) so that a large model never has to cross the wire whole.
   `edit_model` stays capped at 100 ops; large changes go through files.
3. **Generator** (`tools/mcp/voxels2mpd.py`, new, stand-alone, Python + numpy, no GlowBricks import): the
   algorithm of `build.mjs` (greedy plates/tiles with staggered joints, union-find over studs, bridges,
   sections of <= 2000 pieces as submodels) with LDraw output: part ids (plate 1x1 3024 ... 4x8 3035, tile
   1x1 3070b ... 2x4 87079), LDU coordinates (20 per cell, 8 per layer, y down), direct colours
   (`0x2RRGGBB`, which LeoCAD reads as `LC_COLOR_DIRECT`). Input format: the same `v.raw` + `meta.json` as the
   parks, so existing voxel scripts can feed it unchanged.
4. **`check_model {model?, limit?}`** (new tool, `lc_mcpcommands.cpp`): overlaps by oriented bounding boxes
   with a uniform grid as broad phase, and loose pieces by flood fill from the pieces on the ground over the
   connection graph that `lcModel::FindConnectedPieces` (`common/lc_model.cpp:4897`) already uses; factor its
   adjacency building into a helper that handles all pieces in one pass instead of one seed at a time. Answer:
   counts plus the first `limit` offenders with ids and positions. Needs `shadow.bin`/`connections.zip`
   connection data; without it, report "hold not checked" instead of guessing.
5. **Only if the benchmark calls for it:** fixes in LeoCAD for the measured bottleneck (candidates: per-piece
   history state on load, per-piece draw submission for identical submodels). Scope is set after item 1 and
   agreed with the user; it is not planned blind.

### Acceptance test for phase 2: Frankfurt, 10,000,000 bricks

Required by the user as the tough test: the output of `GlowBricks/data/parks/frankfurt` must go into LeoCAD
**through the MCP interface**. What exists there (read only, GlowBricks is not changed): 5096 builds
`data/builds/frankfurt-*.json` (1.46 GB JSON, sections of <= 2000 pieces nested in 57 fields plus 10 extras
such as ships and trams), 19 brick kinds (plates 1x1 to 4x8, tiles 1x1 to 2x4), hex colours, `rot` quarter
turns, `glow`/`effect` on a few pieces, and `data/stories/frankfurt-skyline.json`, whose first scene places
the fields and the extras (some several times, turned).

- **Tool:** `put_model {name, ldraw, replace?}` creates or replaces ONE submodel from LDraw text (it takes the
  place of the planned `set_ldraw`). One section is about 2000 lines and far below the 4 MiB limit, so the
  import is 5096 + 67 + 1 calls, the same shape as GlowBricks' `open_build` + `save_build` per build. It must
  cost time in proportion to the model it writes, not to the project: no full-project refresh, no redraw and
  no undo snapshot of other models per call (a `begin_bulk`/`end_bulk` pair, or a `defer: true` argument,
  that postpones mesh updates and view refresh until the end).
- **Driver:** `tools/mcp/glowbricks_import.py` (stand-alone Python, standard library only, speaks MCP over
  HTTP): reads the GlowBricks build JSON and the first scene of the story, converts each build to LDraw text
  (brick id -> part id, cells/layers -> LDU, lowest-corner position + quarter turn -> part origin + rotation,
  hex -> direct colour, nested `build` -> submodel reference; `glow` and `effect` are dropped and counted),
  sends leaves before parents, builds the root model from the scene, then calls `check_model`,
  `get_model {summary: true}`, `get_snapshot` and `save_project`. Resumable: it skips models that
  `list_models` already reports with the same piece count.
- **Pass criteria:** piece total reported by LeoCAD = 10,000,000 (as `out.json` `total`); 0 overlaps and 0
  loose pieces from `check_model` in the fields (the extras are placed by the scene and are checked as
  sections); snapshots from the story's first camera match `frankfurt/shots` in silhouette and colours;
  the saved `.mpd` loads again with the same counts. Run with the Qt 5 and the Qt 6 binary.
- **Stages:** one section (2000) -> one field (about 186,000) -> all. Record time and memory at each stage.
  If the full size does not load or cannot be shown in acceptable time, that is a finding for item 5, and
  the numbers go to the user; the test is not declared passed at a smaller size.
- The handedness of the conversion (GlowBricks: x right, y back, z up; LDraw: y down) is checked on one small
  asymmetric build against its GlowBricks picture before the big run.

### Update 2026-12-25 evening: GlowBricks now speaks LDraw

GlowBricks commit `7e336fc` ("Use real brick proportions and LDraw colours, and read and write LDraw files")
changes the ground under the Frankfurt test. Checked at 23:00: the engine has `src/engine/ldraw/{parts,read,
write,colors}.ts`, MCP tools `export_ldraw`/`import_ldraw` and `GET /api/ldraw/<build id>.mpd`; colours are
LDraw codes (old `#rrggbb` files count as direct colours); `oper-von-sydney` was re-cut and re-imported in
the new format (20:24 / 22:46). `data/parks/frankfurt/*` and `data/builds/frankfurt-*.json` were still the
old cut (15:49 / 11:41) at that time, so **re-read the folder before starting; assume it will be re-cut.**

What changes in this plan:

- **No own brick mapping.** The driver does not convert GlowBricks JSON. It takes the LDraw text that
  GlowBricks itself writes (`exportLdraw` of the engine, per field, since one export is capped at 200 million
  characters) and feeds it to LeoCAD. `tools/mcp/glowbricks_import.py` becomes `tools/mcp/mpd_import.py`: any
  `.mpd` -> one `put_model` per `0 FILE` section, leaves before parents. It needs nothing from GlowBricks.
  The export step is a few lines of Node next to the park (or `curl` to `/api/ldraw/`), outside this repo.
- **What LeoCAD must read from those files:** standard direct colours `0x2RRGGBB` (done in step 3);
  `0 !GLOWBRICKS` meta lines, which must survive as comments on load and save; sections that hold drawn
  geometry (line types 3 and 4) for special, classic and own bricks, which have no LDraw part; model names
  as GlowBricks writes them (check against the `.ldr/.mpd/.dat` suffix rule of `put_model`).
- **Pass criteria are read at run time**, not fixed here: the piece total from the park's `out.json`, the
  part kinds from the export. The numbers above (5096 builds, 19 kinds) describe the old cut only.
- **Cross-check in both directions:** the `.mpd` that LeoCAD saves after the import is given back to
  GlowBricks' `import_ldraw` for one field (its import limit is 500,000 placed parts), and must come out
  as the same build.
- **Frankfurt is released** (user, 2026-12-25 late evening: "Frankfurt is done"). Checked right after: the
  scripts in `data/parks/frankfurt` are the new ones (21:09 to 22:13). `make.sh <work folder>` makes
  everything from nothing into a work folder of its own (voxels, `final/` about 620 MB, `out.json`,
  `story.json`; needs `dist/`, python3 with numpy and Pillow, 4 GB) and saves to a server only when an
  address is given. The 5096 files `data/builds/frankfurt-*.json` and the `out.json` inside the park folder
  were still the old cut from 11:40 at that time, so **they are not the input**. The run is:
  `sh make.sh <scratchpad work folder>` without an address (nothing in GlowBricks is written), then the
  engine's `exportLdraw` from `dist/` on the builds in that `final/`, then `tools/mcp/mpd_import.py` into
  LeoCAD. If `dist/` is older than the sources, ask the user before building it: that repo is another
  session's work area.
- **Sydney first:** `oper-von-sydney` is already in the new format, so it is the first full-size run,
  before Frankfurt.

Phase 2 verification: generate a small park from an existing voxel file (e.g. `rom/v.raw` cut to one 128x128
field), load it over MCP, `check_model` reports 0 overlaps and 0 loose, a deliberately broken copy (one piece
moved, one support removed) is reported correctly, `get_snapshot` shows it. Then the largest size that the
benchmark allowed.

## Phase 3: close the gap to Stud.io (BrickLink Studio)

Asked for by the user after reading https://theearlofbricks.com/blog-studio-what-is-stud-io/ (part 1 of a
20-part series; it names features without depth). The user chose all four packages. Rule for every feature:
**one core function, used by a command in the window and by an MCP tool**, so Claude can do what the user
can do; tests for the core function; both Qt versions. Each package starts with a short design step by the
coding agent (read the existing code, propose the data model and UI, list risks) that Fable checks before code
is written, then the usual code (Opus) / review (Fable) / fix (Opus) cycle and its own commits.

Gap table (LeoCAD state checked in the code on 2026-12-25):

| Stud.io, per the article | LeoCAD today | Package |
|---|---|---|
| Mirror a section of a model | no mirror command | A |
| Snapping incl. ball/socket and hinges | stud, axle, clip snap (PR #1076); `SNAP_SPH`/`SNAP_FGR` data is loaded (`common/lc_connectionloader.cpp`), snapping unverified | A |
| Collision and stability feedback (not in the article, known Stud.io feature) | none in the window; `check_model` planned in phase 2 | A |
| Search parts by the sets they appeared in | set inventory import only (`common/lc_setsdatabasedialog.cpp`, Rebrickable) | B |
| Parts list to a BrickLink Wanted List | XML export exists (`Project::ExportBrickLink`) | B |
| Exchange with Stud.io | LDraw only; cannot open `.io` files | B |
| Instruction maker: automatic steps, callouts, camera per step, page breaks, layout, PDF | basic dialog: page setup, step properties, parts list, print (`common/lc_instructions.*`, `lc_instructionsdialog.*`, about 1000 lines) | C |
| Photoreal render in a few clicks | external POV-Ray or Blender set up by the user (`qt/lc_renderdialog.*`, `common/lc_blenderpreferences.*`) | D |
| Part Designer: printed tiles, torsos, stickers | renders `!TEXMAP` parts, no designer; now pictures on flat faces, see [decorate.md](decorate.md) | D |
| BrickLink account, cloud saving, community gallery | none | **not closable**: closed BrickLink services; out of scope, said so to the user |

Already equal or ahead: free, full library and colours, search by name/number/category, 90 degree and fine
rotation, clone and array, shortcuts, submodels, LDraw files, and Linux, which Stud.io does not have.

### Package A: building aids (first; builds on `check_model` from phase 2 item 4)

- **Mirror:** mirror the selection across a plane through its centre or a picked point, as copy or in place,
  one undo step. Mirrored geometry is not enough: left/right part pairs must be swapped (a table of pairs;
  look for an existing source such as LDraw part naming or the LDCad/`shadow.bin` data before writing one)
  and parts without a mirror twin get a rotation that puts them in the mirrored place, with a warning listing
  those that cannot be mirrored. MCP: op `mirror {pieces, axis, at?, copy?}` in `edit_model`.
- **Collision and stability in the window:** the overlap and loose-piece analysis of `check_model` moves
  into a core class; View menu toggle "Highlight problems" tints overlapping and loose pieces, a status
  bar count, and a list dialog that selects them. Runs after edits with a debounce and off the GUI thread on a
  snapshot of transforms; switched off automatically above a piece count taken from the phase 2 benchmark.
- **Ball/socket and hinge snapping:** test `SNAP_SPH` and `SNAP_FGR` placement with real parts from the full
  library (ball joint, hinge plate, click hinge) in `tests/lc_modelinstance_test.cpp` style; fix what does
  not snap in `common/lc_placement.cpp`. Add "rotate about the connection" for a selected hinged part
  (angle steps for click hinges) if the connection data gives the axis. MCP: `attach {piece or part, to,
  connector?}` using the same solver, the connection-aware placement that phase 1 left out.

### Package B: exchange and parts

- **Stud.io `.io` files:** from memory, not verified: a zip archive, in newer versions password protected,
  that holds the model as LDraw text plus Studio-only files. Step 1 is to verify this on real files (the user
  provides one or two, or they are taken from public sources) and to check whether `common/lc_zipfile.*` can
  read the encryption used. Then: File > Import for `.io` (model, colours, submodels; Studio-only data is
  listed as skipped), and export only if the format proves simple and stable. If the files turn out to be
  protected in a way that must not be worked around, stop and report. MCP: `open_project` accepts `.io`.
- **Which sets contain this part:** in the part context menu and as MCP tool `find_sets {part, color?}`,
  through the Rebrickable API that the sets dialog already uses (same key handling, results cached on
  disk; network errors as plain messages, never a blocking dialog on the MCP path).
- **Wanted List check:** before `Project::ExportBrickLink`, flag part and colour pairs that do not exist
  (from Rebrickable's part-colour data, cached) and parts without a BrickLink id mapping; a report dialog
  with "select these pieces". MCP: `get_parts_list {check: true}` and `export {format: "bricklink"}`.
  No prices: BrickLink's price data needs seller API keys; said so in the docs.

### Package C: instruction maker (largest)

Extends `lcInstructions` and the instructions dialog; step data stays in the model as LDraw meta lines so
that files remain readable by other programs.
- **Automatic steps:** suggest steps for a model without them: bottom up by layers, connected pieces
  together (connection graph of package A), a size limit per step, submodels as their own sequence. Shown
  as a preview that the user accepts; one undo step. MCP: `suggest_steps {model?, max_per_step?}`.
- **Camera per step:** stored per step (LeoCAD already saves cameras and per-step rotation metas; check
  `ROTSTEP` support first and reuse it), editable in the instructions dialog.
- **Callouts:** a submodel built once and shown as a boxed mini sequence on the parent's page with a
  multiplier; layout engine for page items (step image, parts list, callout, step number) with automatic
  placement and manual override, page breaks.
- **PDF export:** `QPdfWriter` directly, vector text, images at a chosen resolution, without going through
  the print dialog. MCP: `export_instructions {path, format: pdf|png, pages?}` and `get_instructions_page`
  returning a page image so that a model can check the result.
- Before design: read how LPub3D lays out LDraw instructions, as a reference for meta commands worth
  being compatible with; do not copy code.

### Package D: render and part designer (most uncertain; design step decides the size)

- **One-click render:** auto-detect Blender and POV-Ray (PATH, usual install folders, the existing
  preferences), a preset list (studio light, outdoor, turntable) and a single "Render" action with progress
  and cancel in the existing render dialog; clear guidance when neither is installed. Not a new built-in
  renderer. MCP: `render {preset, width, height, path}` that returns when the image exists, with a time limit.
- **Part designer:** put an image on a face of a tile, panel or torso: pick part and face, place and scale
  the image, save as a project-local part that uses `!TEXMAP` (LeoCAD renders these already), embedded in
  the `.mpd` so that the file is self-contained. MCP: `decorate_part {part, face, image_path, ...}`; the
  image path follows the file rules of the other tools.

### Phase 3 verification

Per package: unit and integration tests under Qt 5 and Qt 6; the window command tried by hand under xvfb with
a screenshot; the MCP tool called over HTTP; one end-to-end task done by Claude through MCP only (A: build
a symmetric model with `mirror` and get it free of problems; B: open a `.io` file and export a checked
Wanted List; C: produce a PDF for a 100-piece model with one callout and look at the pages; D: render a
decorated tile). A comparison table against the article is filled in at the end, feature by feature, with
"same", "different" or "not done" and the reason.

## Execution

Work on a branch `mcp-server`. No commit or push unless the user asks. Phase 1 (the MCP core above) is
finished, reviewed and fixed before phase 2 starts; phase 2 runs through the same code/review/fix cycle.

1. **Step 0 (Fable, main session):** build `master` with Qt 5 and with Qt 6 (`qmake`/`qmake6`, `make -j8`) and
   run the two existing test targets under both to get a baseline; note any test that already fails.
2. **Code (Opus subagents, `model: opus`), in this order; each must build before the next starts:**
   Every step ends with a clean build and green tests under Qt 5 **and** Qt 6.
   1. `lc_mcpprotocol` + `lc_mcpcommands` skeleton with the read-only tools, plus unit tests.
   2. `lc_mcpserver` (HTTP), command-line options, profile keys, application wiring.
   3. Editing tools (`edit_model`, steps, undo, `set_ldraw`, project and file tools), `get_snapshot`, `export`.
   4. `lc_mcpstdio` with the proxy mode; preferences UI; status bar; docs; `.mcp.json`.
   Steps 1 and 2 touch different files and can run in parallel; 3 and 4 follow.
3. **Review (Fable):** `/code-review` on the branch diff, plus a security pass over the HTTP parser, the
   Host/Origin/token checks, the file tools and every path that could open a dialog.
4. **Fix (Opus subagent):** apply the confirmed findings; then Fable re-checks only those findings.
5. Final verification (below) by the main session.

## Verification

- **Unit tests** in `tests/` (new `lc_mcp_test.cpp`, declared in `tests/lc_tests.h`, sources added to
  `tests/tests.pro`): JSON-RPC framing and errors, `initialize`/`tools/list`, schema validation, the HTTP
  parser with malformed, oversized and split requests, Host/Origin/token rejection.
- **Integration tests** in `tests/lc_modelinstance_test.cpp` style (target `model_instances.pro`, built-in
  parts library, `QT_QPA_PLATFORM=offscreen`): `edit_model` adds/moves/paints/removes; a failing op leaves the
  model unchanged; one call is one undo step; ids survive undo/redo; `get_ldraw`/`set_ldraw` round trip.
- **Build and run both test targets with Qt 5 and with Qt 6** as `tests/README.md` describes (four runs); the
  model-instance target once offscreen and once under `xvfb-run` with `LEOCAD_TEST_NATIVE_INTERFACE=1`.
- The end-to-end checks below are done with the Qt 5 binary and repeated with the Qt 6 binary.
- **End to end:** start `xvfb-run build/release/leocad --mcp-http -l <library.bin>`, then with `curl`:
  `initialize`, `tools/list`, `edit_model` with a few bricks, `get_snapshot` (look at the PNG), `save_project`
  to the scratchpad and reload it. The same over `--mcp-stdio` with piped JSON lines, once as host and once as
  proxy to the running instance. Check that stdout carries only JSON-RPC.
- **With Claude:** `claude mcp add --transport http leocad http://127.0.0.1:3845/mcp`, ask it to build a small
  house, watch the window.
- Existing behaviour unchanged: `leocad -i out.png model.ldr` and the other exports still work, and no port is
  opened without the flag or preference.

## Corrections found while coding (2026-12-25, step 1)

- **Direct colours:** on model lines LeoCAD does not read the LDraw standard form `0x2RRGGBB` (it becomes an
  unknown colour); it reads `0x80RRGGBB` / its decimal form. Step 3 makes the model-line loader accept
  `0x2RRGGBB` as a direct colour as well (the mesh loader already does, `common/lc_meshloader.cpp:1652`), and
  the MCP colour helper accepts `"#rrggbb"`. The generator and the Frankfurt driver then write standard LDraw.
- **History API** (replaced by upstream's `BeginEdit`/`EndEdit`/`CancelEdit` in the meantime): `BeginHistorySequence`/`EndHistorySequence`/`RevertHistorySequence` are protected and
  `SetObjectsProperty` opens its own sequence. `edit_model` therefore gets one new public batch method on
  `lcModel` that applies a list of piece edits inside a single sequence; it does not chain the existing setters.
- **Main window:** undo, redo, step and property edits dereference `gMainWindow`, so editing tools need one
  (also in tests); `RenderStepImageWithReadyAssets` is protected and needs a public entry without dialogs.
- **Load speed:** `lcModel::AddPiece(lcPiece*)` scans the piece list, so loading is quadratic per model. Fine
  at 2000 per section; fixed in its own step, phase 2 item 1a.
- **Known flake, not ours:** `SaveDialogSuffix` hangs in about 1 of 20 Qt 5 runs on unmodified `master` too.

## Refactoring backlog (found, not done; each needs a decision before it becomes a step)

- `lcModel` (6685 lines, about 200 methods): piece container, history, selection, step handling, mouse tools,
  rendering and dialogs in one class.
- 174 direct `gMainWindow` uses in `lc_model.cpp`, 39 in `lc_view.cpp`, 26 in `project.cpp`: core depends on UI.
- `tests/lc_modelinstance_test.cpp` (7997 lines): one test class for everything; order-dependent in places
  (`TexmapFallbackLoading` breaks after any test that starts the renderer; `SaveDialogSuffix` flake).
- `common/lc_blenderpreferences.cpp` (3915 lines): only relevant when package D touches rendering.

