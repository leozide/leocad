"""Checks run in one persistent namespace across native document changes."""

import io
import json
import os
from contextlib import redirect_stdout
from enum import StrEnum
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Thread
from unittest import TestCase

import leocad
from leocad import (
    Camera, DocumentError, Error, File, InvalidHandleError, Light, Model, Piece,
    get_current_file, set_current_file,
)


def check_help():
    output = io.StringIO()
    with redirect_stdout(output):
        help(leocad)
        help(File)
        help(File.open)
        help(Piece.rotation)
        help(Piece.step_hide)
        help(Piece.transform)
        help(Model.name)
        help(Model.current_step)
        help(Model.edit)
        help(Model.set_selection)
        help(Piece.color)
    text = output.getvalue()
    for phrase in ("Work with LeoCAD files", "API_VERSION is the version",
                   "Create an untitled background file", "Load a background file",
                   "Replace contents in place", "propagate exceptions",
                   "Euler angles in degrees", "First hidden step",
                   "Submodels dialog rules", "Navigate without undo",
                   "Group writes to this model", "integer code from the loaded palette",
                   "Multiply (x, y, z, 1) on the left", "get_add_keys",
                   "add_keys accepts only True, False, or None", "set_selection",
                   "Mutable set-like view", "Assign an iterable to replace selection", "selected", "focused"):
        assert phrase in text, (phrase, text)


check_help()
check = TestCase()
for owner, name, values in (
    (Camera, "Viewpoint", ("front", "back", "top", "bottom", "left", "right", "home")),
    (Camera, "Projection", ("perspective", "orthographic")),
    (Light, "Type", ("point", "spot", "directional", "area")),
    (Light, "AreaShape", ("rectangle", "square", "disk", "ellipse")),
):
    enum = getattr(owner, name)
    assert issubclass(enum, StrEnum) and enum.__module__ == "leocad"
    assert enum.__qualname__ == f"{owner.__name__}.{name}"
    assert tuple(enum) == values
    for value in values:
        assert enum(value) is enum[value.upper()]
assert not hasattr(Camera, "orthographic")

assert get_current_file() is None
with check.assertRaises(DocumentError):
    leocad.save_file()
with check.assertRaises(DocumentError):
    leocad.save_file_as("no-current.ldr")
assert issubclass(DocumentError, Error)
assert not hasattr(File, "current") and not hasattr(File, "new")
for cls in (Model, Piece, Camera, Light):
    with check.assertRaises(TypeError):
        cls()


def check_untitled():
    global untitled, original
    untitled = get_current_file()
    assert isinstance(untitled, File)
    assert untitled == get_current_file()
    assert untitled.path is None and untitled.title and not untitled.modified
    (original,) = untitled.models
    assert isinstance(original, Model)
    assert original == untitled.main_model == untitled.active_model
    assert original.current_step == 1
    assert not original.pieces and not original.cameras and not original.lights
    with check.assertRaises(AttributeError):
        untitled.path = "other.ldr"
    with File() as fresh:
        fresh.main_model.name = "Assembly.MPD"
        assert fresh.main_model.name == "Assembly.MPD" and fresh.modified
    original.name = original.name
    original.current_step = 3
    assert original.current_step == 3 and original.last_step == 1 and not untitled.modified
    with check.assertRaises(AttributeError):
        original.last_step = 4
    original.current_step = 1

    check_worker(get_current_file, lambda: untitled.models, lambda: original.name, lambda: original.last_step)


def check_part_search():
    search = leocad.search_parts
    check_worker(lambda: search("brick"), lambda: leocad.get_part("3001.dat"))
    hits = search("  BrIcK   3001  ")
    assert isinstance(hits, tuple) and hits
    assert all(isinstance(hit, leocad.PartSummary) for hit in hits)
    assert all("brick" in hit.description.lower() and "3001" in hit.part_id for hit in hits)
    exact = search("3001.DAT", limit=1)[0]
    assert exact.part_id == "3001.dat" and "Brick" in exact.description
    assert {key for key in dir(exact) if not key.startswith("_")} == {"part_id", "description"}
    assert not search("3001.dat", description_only=True)
    for query, expected in (("BRICK 2 x 4", "3001.dat"), ("Brick 1X4", "3010.dat"),
                            ("plate 2x4", "3020.dat"), ("tile 2 x 4", "87079.dat")):
        assert search(query, description_only=True, limit=1)[0].part_id == expected
    assert "Round" in search("round brick 2 x 2", limit=1)[0].description
    filters = {"exclude_patterned": "3001p01.dat", "exclude_stickers": "003238a.dat",
               "exclude_aliases": "10201.dat"}
    for option, part_id in filters.items():
        assert search(part_id, limit=1)[0].part_id == part_id
        assert all(hit.part_id != part_id for hit in search(part_id, **{option: True}))
        others = {key: True for key in filters if key != option}
        assert search(part_id, **others)[0].part_id == part_id
    for option in (*filters, "description_only"):
        with check.assertRaises(TypeError):
            search("brick", **{option: 1})
    assert search("3001d01.dat", exclude_patterned=True)
    assert not search("3001d01.dat", exclude_stickers=True)
    options = {key: True for key in filters}
    assert search("3001.dat", **options)[0].part_id == "3001.dat"
    page = search("brick", limit=6, **options)
    assert len(page) == 6
    assert [hit.part_id for hit in page[2:]] == [
        hit.part_id for hit in search("brick", offset=2, limit=4, **options)]
    with check.assertRaises(AttributeError):
        exact.description = "other"
    ids = [part.part_id for part in search("", limit=8)]
    assert len(ids) == 8 and ids == sorted(ids, key=str.upper)
    assert [part.part_id for part in search("", offset=3, limit=5)] == ids[3:]
    assert search("brick", limit=0) == search("unknown-part-xyz.dat") == ()
    assert not search("missing-python-fixture.dat")
    assert not search("missing-python-fixture")
    with check.assertRaises(KeyError):
        leocad.get_part("missing-python-fixture.dat")
    for value in (-1, 2**100):
        with check.assertRaises(ValueError):
            search("", limit=value)
        with check.assertRaises(ValueError):
            search("", offset=value)
    for value in (False, 2.5, "3"):
        with check.assertRaises(TypeError):
            search("", limit=value)
    with check.assertRaises(TypeError):
        search(123)
    with check.assertRaises(ValueError):
        search("3001.dat\0")


def check_part_info():
    with check.assertRaises(TypeError):
        leocad.get_part(b"3001.dat")
    with check.assertRaises(ValueError):
        leocad.get_part("")
    with check.assertRaises(KeyError):
        leocad.get_part("unknown-part-xyz.dat")
    with File() as file:
        local = file.models.add("LocalOnly.ldr")
        assert not leocad.search_parts(local.name)
        with check.assertRaises(KeyError):
            leocad.get_part(local.name)

    part = leocad.get_part("3001.DAT")
    assert isinstance(part, leocad.PartInfo)
    fields = {key for key in dir(part) if not key.startswith("_") and not callable(getattr(part, key))}
    assert fields == {"part_id", "description", "bounds", "connections"}
    for field in fields:
        with check.assertRaises(AttributeError):
            setattr(part, field, None)
    hit = leocad.search_parts(part.part_id)[0]
    assert (part.part_id, part.description) == (hit.part_id, hit.description)
    assert part.bounds.min == (-40, -20, -24), part.bounds.min
    assert part.bounds.max == (40, 20, 4), part.bounds.max
    connections = part.connections
    assert isinstance(connections, tuple) and connections
    del part
    for connector in connections:
        assert isinstance(connector, leocad.Connection)
        assert len(connector.frame) == 4 and all(len(row) == 4 for row in connector.frame)
        assert connector.frame[3][3] == 1 and len(connector.scale) == 3
        assert isinstance(connector.group, str)
    cylinder = next(c.shape for c in connections if isinstance(c.shape, leocad.CylinderConnection))
    assert cylinder.gender in ("male", "female") and cylinder.sections
    assert cylinder.sections[0].radius > 0 and cylinder.sections[0].length > 0
    assert get_current_file() == untitled and not untitled.modified


def check_connection_shapes(part):
    clip, fingers, generic, bar, axle, hole = part.connections
    assert isinstance(clip.shape, leocad.ClipConnection) and clip.shape.radius == 4
    assert isinstance(fingers.shape, leocad.FingersConnection)
    assert fingers.shape.widths == (2, 4) and fingers.shape.first_gender == "male"
    assert isinstance(generic.shape, leocad.GenericConnection)
    assert generic.shape.bounds_shape == "box" and generic.shape.dimensions == (1, 2, 3)
    assert generic.group == "test" and generic.frame[3] == (4, 5, 6, 1)
    assert generic.scale == (2, 1, 1)

    assert clip.is_compatible_with(other=bar) is True
    assert clip.is_compatible_with(generic) is False
    assert clip.get_matings(generic) == ()
    matings = clip.get_matings(other=bar)
    assert isinstance(matings, tuple) and [m.direction for m in matings] == [1, -1]
    for mating in matings:
        assert isinstance(mating, leocad.ConnectionMating)
        assert (mating.first_offset, mating.second_offset) == (4, 10)
        assert mating.travel == 6 and mating.travel_on_first is False
        assert mating.axle_in_round_hole is False and mating.clip_bar_half_span == 10
    reverse = bar.get_matings(clip)[0]
    assert (reverse.first_offset, reverse.second_offset) == (10, 4)
    assert reverse.travel_on_first is True
    fit = axle.get_matings(hole)[0]
    assert fit.axle_in_round_hole is True and fit.clip_bar_half_span == 0
    assert fit.travel == 30 and fit.travel_on_first is True
    for field in ("first_offset", "second_offset", "direction", "travel", "travel_on_first",
                  "axle_in_round_hole", "clip_bar_half_span"):
        with check.assertRaises(AttributeError):
            setattr(fit, field, None)
    for method in (clip.is_compatible_with, clip.get_matings):
        with check.assertRaises(TypeError):
            method(None)
    check_worker(lambda: clip.is_compatible_with(bar), lambda: clip.get_matings(bar))


def check_part_image(gui):
    part = leocad.get_part("3001.dat")
    with TemporaryDirectory() as directory:
        path = Path(directory) / "綠.png"
        size = dict(width=128, height=80)
        check_worker(lambda: part.save_image(path))
        for args in (dict(color=True), dict(width=True), dict(orientation="front"), dict(transparent=1)):
            with check.assertRaises(TypeError):
                part.save_image(path, **args)
        for args in (dict(width=0), dict(height=32769), dict(color=-1),
                     dict(orientation=(1, 2)), dict(orientation=(0, float("nan"), 0))):
            with check.assertRaises(ValueError):
                part.save_image(path, **args)
        assert not path.exists()
        if gui:
            assert part.save_image(path, color=4, **size)
            red = path.read_bytes()
            assert red.startswith(b"\x89PNG") and red[16:24] == bytes((0, 0, 0, 128, 0, 0, 0, 80))
            assert red[25] == 6
            assert part.save_image(path, color=1, **size)
            blue = path.read_bytes()
            assert blue != red
            assert part.save_image(path, color=1, orientation=(90, 0, 0), **size)
            assert path.read_bytes() != blue
            assert part.save_image(str(path), transparent=False, **size)
            assert path.read_bytes()[25] == 2
            with check.assertRaises(DocumentError):
                part.save_image(path / "missing.png", **size)
        else:
            with check.assertRaises(DocumentError):
                part.save_image(path, **size)
    assert get_current_file() == untitled and not untitled.modified and not original.pieces


def check_add_pieces():
    with File() as file:
        model = file.main_model
        check_worker(lambda: model.add_pieces([]))
        assert model.add_pieces([]) == () and not file.modified
        first = dict(part_id="3001.dat", color=4, step_show=2)
        with check.assertRaisesRegex(ValueError, r"pieces\[1\].*not-a-real-part.dat.*Expected a known part"):
            model.add_pieces([first, dict(part_id="not-a-real-part.dat")])
        with check.assertRaisesRegex(TypeError, r"pieces\[0\].*dictionary"):
            model.add_pieces([None])
        assert not model.pieces and not file.modified
        added = model.add_pieces([first, dict(part_id="3020.dat", position=(1, 2, 3))])
        assert added == (model.pieces[1], model.pieces[0])
        assert added[0].color == 4 and added[1].position == (1, 2, 3)
        child = file.models.add("Child")
        instance, = model.add_pieces([dict(part_id=child)])
        assert instance.submodel == child
        before = model.pieces[:]
        with check.assertRaisesRegex(ValueError, r"pieces\[1\].*Child.ldr.*step_show"):
            model.add_pieces([first, dict(part_id=child, step_show=2, step_hide=1)])
        with check.assertRaisesRegex(TypeError, r"pieces\[1\].*3001.dat.*incompatible function arguments"):
            model.add_pieces([first, dict(part_id="3001.dat", unknown=True)])

        def interrupted():
            yield first
            raise RuntimeError("interrupted")

        with check.assertRaisesRegex(RuntimeError, r"pieces\[1\]: interrupted"):
            model.add_pieces(interrupted())
        assert model.pieces[:] == before and added[0].color == 4
        with model.edit("Outer edit"):
            with check.assertRaises(DocumentError):
                model.add_pieces([first])
        assert model.pieces[:] == before
    with check.assertRaises(InvalidHandleError):
        model.add_pieces([])


def check_parts_list():
    with File() as file:
        model = file.main_model
        assert model.get_parts_list() == []
        child = file.models.add("Child")
        child.pieces.add("3001.dat")
        child.pieces.add("3001.dat", color=14)
        model.pieces.add(child, color=4)
        model.pieces.add(child, color=1, step_show=2)
        model.pieces.add("3001.dat", color=4)
        model.pieces.add("3002.dat", step_show=1).step_hide = 2
        model.current_step = 1
        counts = model.get_parts_list()
        assert counts == [("3001.dat", 1, 1), ("3001.dat", 4, 2), ("3001.dat", 14, 2)], counts
        assert child.get_parts_list() == [("3001.dat", 14, 1), ("3001.dat", 16, 1)]
        check_worker(model.get_parts_list)
        model.current_step = 2
        assert model.get_parts_list() == counts
    with check.assertRaises(InvalidHandleError):
        model.get_parts_list()


def check_model_geometry(gui):
    with File() as file, TemporaryDirectory() as directory:
        model = file.main_model
        camera = model.cameras.add(position=(0, -100, 0), target=(0, 0, 0))
        assert model.bounds is None
        camera.frame()
        assert camera.position == (0, -100, 0)
        with check.assertRaises(ValueError):
            camera.frame(width=0)
        with check.assertRaises(TypeError):
            camera.set_viewpoint("top")
        with check.assertRaises(ValueError):
            camera.set_viewpoint((0, 0, 0))
        with check.assertRaises(ValueError):
            camera.set_viewpoint((1, 0, 0), (0, 0, 0), (1, 0, 0))
        camera.set_viewpoint((0, 0, 20))
        assert camera.target == (0, 0, 0) and camera.up == (0, 1, 0)
        camera.set_viewpoint((1, -10, 0), (1, 0, 0), (0, 1, 1))
        assert camera.target == (1, 0, 0) and camera.up == (0, 0, 1)
        with model.edit("Initial viewpoint", add_keys=True):
            camera.set_viewpoint(Camera.Viewpoint.TOP)
        assert camera.position == (0, 0, 1250) and camera.up == (0, 1, 0)

        child = file.models.add("Child")
        brick = child.pieces.add("3001.dat", position=(10, 0, 0))
        instance = model.pieces.add(child, position=(100, 20, 30), rotation=(0, 0, 90), step_show=2)
        assert brick.submodel is None and instance.submodel == child
        with check.assertRaises(AttributeError):
            instance.submodel = None
        with check.assertRaises(AttributeError):
            model.bounds = None
        check_worker(lambda: model.bounds, lambda: instance.submodel, camera.frame,
                     lambda: camera.set_viewpoint(Camera.Viewpoint.FRONT))
        model.current_step = 1
        assert model.bounds is None
        model.current_step = 2
        bounds = model.bounds
        for actual, expected in zip(bounds.min + bounds.max, (80, -10, 6, 120, 70, 34)):
            check.assertAlmostEqual(actual, expected, places=4)

        with model.edit("Frame from the front", add_keys=True):
            camera.set_viewpoint(Camera.Viewpoint.FRONT)
            camera.frame(width=200, height=100)
        model.current_step = 1
        assert camera.position == (0, 0, 1250) and camera.target == (0, 0, 0)
        model.current_step = 2
        assert camera.target == (100, 30, 20) and camera.up == (0, 0, 1)
        for projection in Camera.Projection:
            camera.projection = projection
            camera.frame(width=200, height=100)
            assert camera.target == (100, 30, 20), camera.target
            assert camera.position[0::2] == (100, 20) and camera.up == (0, 0, 1)
            wide = camera.position
            camera.frame(width=50, height=200)
            assert camera.position[1] < wide[1]
            if gui:
                path = Path(directory) / "framed.png"
                assert model.save_image(path, camera=camera, width=50, height=200)
                image = path.read_bytes()
                assert model.save_image(path, camera=camera, width=50, height=200, first_step=1)
                assert path.read_bytes() != image
        instance.step_hide = 3
        model.current_step = 3
        assert model.bounds is None


def check_colors_and_images(gui):
    check_add_pieces()
    check_parts_list()
    check_model_geometry(gui)
    check_part_image(gui)
    colors = leocad.get_colors()
    assert isinstance(colors, tuple) and all(isinstance(c, leocad.ColorInfo) for c in colors)
    palette = {c.code: c for c in colors}
    assert len(palette) == len(colors) and 16 in palette
    assert palette[4].name == "Red" and palette[4].rgba[3] == 1
    assert all(isinstance(c.rgba, tuple) and len(c.rgba) == 4 and
               all(0 <= channel <= 1 for channel in c.rgba) for c in colors)
    assert any(0 < c.rgba[3] < 1 for c in colors)
    for attr in ("name", "code", "rgba"):
        with check.assertRaises(AttributeError):
            setattr(colors[0], attr, None)

    with TemporaryDirectory() as directory, File() as file:
        model = file.main_model
        brick = model.pieces.add("3001.dat", color=palette[4].code, step_show=2)
        assert brick.color == 4 and model.last_step == 2
        brick.step_hide = 5
        assert model.last_step == 5
        brick.step_hide = None
        assert model.last_step == 2
        model.current_step = 1
        path = Path(directory) / "模型%1-.png"
        check_worker(leocad.get_colors, lambda: model.save_image(path))
        for kwargs in (dict(width=True), dict(height=1.5), dict(step=True), dict(first_step=False),
                       dict(last_step="2"), dict(transparent=1), dict(camera="Front"),
                       dict(viewpoint="top"), dict(latitude=True, longitude=45)):
            with check.assertRaises(TypeError):
                model.save_image(path, **kwargs)
        for kwargs in (dict(width=0), dict(height=32769), dict(width=2**80),
                       dict(latitude=30), dict(longitude=30), dict(latitude=361, longitude=0),
                       dict(viewpoint=Camera.Viewpoint.TOP, latitude=30, longitude=45),
                       dict(step=0), dict(step=3), dict(step=1, first_step=1), dict(step=1, last_step=2),
                       dict(first_step=0), dict(last_step=3), dict(first_step=2, last_step=1)):
            with check.assertRaises(ValueError):
                model.save_image(path, **kwargs)
        with model.edit("Export"):
            with check.assertRaises(DocumentError):
                model.save_image(path)
        pose = dict(position=(0, -300, 80), target=(0, 0, 0))
        camera = model.cameras.add(position=(300, 0, 80), target=pose["target"])
        with check.assertRaises(ValueError):
            original.save_image(path, camera=camera)
        with check.assertRaises(ValueError):
            model.save_image(path, viewpoint=Camera.Viewpoint.FRONT, camera=camera)
        removed_camera = model.cameras.add(**pose)
        model.cameras.remove(removed_camera)
        with check.assertRaises(InvalidHandleError):
            model.save_image(path, camera=removed_camera)
        assert not path.exists()
        if gui:
            size = dict(width=96, height=64)
            extensionless = path.with_suffix("")
            assert model.save_image(extensionless, first_step=2)
            assert extensionless.read_bytes().startswith(b"\x89PNG")
            assert model.save_image(path, **size)
            data = path.read_bytes()
            assert data.startswith(b"\x89PNG") and data[16:24] == bytes((0, 0, 0, 96, 0, 0, 0, 64))
            assert data[25] == 6  # PNG RGBA
            assert model.save_image(path, first_step=1, last_step=2, **size)
            assert path.with_stem("模型%1-01").read_bytes() == data
            assert path.with_stem("模型%1-02").read_bytes() != data
            assert model.save_image(path, step=2, viewpoint=Camera.Viewpoint.TOP, **size)
            top = path.read_bytes()
            assert model.save_image(path, step=2, latitude=30, longitude=45, **size)
            assert path.read_bytes() != top and len(model.cameras) == 1
            assert model.save_image(path, step=2, **size)
            assert path.read_bytes() == path.with_stem("模型%1-02").read_bytes()
            assert model.current_step == 1
            assert model.save_image(str(path), last_step=2, transparent=False, **size)
            assert path.read_bytes()[25] == 2  # PNG RGB
            fixed = model.cameras.add(**pose)
            with model.edit("Initial camera pose", add_keys=True):
                camera.position = pose["position"]
            model.current_step = 3
            with model.edit("Move camera", add_keys=True):
                camera.position = (300, 0, 80)
            model.current_step = 1
            assert model.save_image(path, first_step=2, camera=None, **size)
            assert model.last_step == 3
            default_image = path.read_bytes()
            assert model.save_image(path, first_step=2, last_step=3, camera=camera, **size)
            for step in (2, 3):
                assert model.save_image(path, first_step=step, camera=fixed, **size)
                frame = path.with_stem(f"模型%1-{step:02}").read_bytes()
                if step == 2:
                    assert frame == path.read_bytes()
                else:
                    assert frame != path.read_bytes()
            assert camera.position == fixed.position == pose["position"]
            with check.assertRaises(DocumentError):
                model.save_image(path / "missing.png", camera=camera, **size)
            assert model.save_image(path, first_step=2, **size)
            assert path.read_bytes() == default_image
        else:
            with check.assertRaises(DocumentError):
                model.save_image(path, width=96, height=64)
        assert model.current_step == 1 and get_current_file() == untitled
    with check.assertRaises(InvalidHandleError):
        model.save_image(path)


def check_worker(*getters):
    rejected = []

    def worker():
        for getter in getters:
            try:
                getter()
            except RuntimeError:
                rejected.append(True)

    thread = Thread(target=worker)
    thread.start()
    thread.join()
    assert len(rejected) == len(getters)


def check_mpd():
    global document, snapshot, main, child, removed
    assert untitled.title and original.name
    assert untitled.models[:] == (original,)
    document = get_current_file()
    assert document != untitled
    assert document.path.endswith("模型.mpd")
    assert document.title == "模型.mpd"
    assert not document.modified
    snapshot = document.models[:]
    assert isinstance(snapshot, tuple)
    assert all(isinstance(model, Model) for model in snapshot)
    assert [model.name for model in snapshot] == ["Main.ldr", "B.ldr", "C.ldr"]
    main = document.main_model
    _, child, removed = snapshot
    assert main == document.active_model == snapshot[0]
    for handle in (document, main):
        with check.assertRaises(TypeError):
            hash(handle)


def check_scene():
    global rotated, pieces, camera, light, removed_piece
    rotated, second, reference = main.pieces
    assert rotated != second
    assert rotated.part_id == second.part_id == "3001.dat"
    assert (rotated.color, second.color) == (4, 14)
    assert reference.part_id == child.name and reference.color == 16
    assert rotated.position == (10, 20, 30)
    assert rotated.rotation == (0, 0, 90)
    assert rotated.rotation_matrix == ((0, 1, 0), (-1, 0, 0), (0, 0, 1))
    assert rotated.transform == (
        (0, 1, 0, 0),
        (-1, 0, 0, 0),
        (0, 0, 1, 0),
        (10, 20, 30, 1),
    )
    assert not main.cameras and not main.lights
    pieces = tuple(child.pieces)
    (camera,) = child.cameras
    (light,) = child.lights
    (removed_piece,) = removed.pieces
    assert isinstance(pieces[0], Piece) and len(pieces) == 2
    assert isinstance(camera, Camera) and camera.projection is Camera.Projection.ORTHOGRAPHIC
    assert camera.name == "Detail" and camera.fov_degrees == 42
    assert camera.up == (0, 0, 1)
    assert isinstance(light, Light) and light.type is Light.Type.SPOT
    assert light.name == "Key light"
    for collection in (child.pieces, child.cameras, child.lights):
        assert collection[:] == tuple(collection)
    assert not hasattr(pieces[0], "id")
    assert not hasattr(light, "direction")
    check_worker(
        lambda: child.pieces,
        lambda: rotated.part_id,
        lambda: camera.target,
        lambda: light.color,
    )
    check_step(1)


def check_model_writes():
    check_worker(
        lambda: setattr(child, "name", "Worker"),
        lambda: setattr(child, "current_step", 2),
    )
    for value in (None, True, 1.5, "2"):
        with check.assertRaises(TypeError):
            child.current_step = value
    for value in (0, -1, 100001, 2**32, 2**100):
        with check.assertRaises(ValueError):
            child.current_step = value
    with check.assertRaises(TypeError):
        child.name = 42
    for value in ("", " ", "A\nB", "main", "C.LDR"):
        with check.assertRaises(ValueError):
            child.name = value
    check_step(1)
    child.current_step = 2
    check_step(2)
    child.current_step = 1
    check_step(1)
    assert document.active_model == main and not document.modified

    with File(document.path) as other:
        target = other.models[1]
        target.current_step = 2
        assert target.pieces[0].position == (30, 0, 0) and not other.modified
        target.name = "B"
        assert not other.modified
        with check.assertRaises(RuntimeError):
            with target.edit("Recolor"):
                target.pieces[0].color = 4
                target.name = "Roue arrière"
                raise RuntimeError()
        assert target.pieces[0].color == 1
        assert target.name == "Roue arrière.ldr"
        assert other.main_model.pieces[-1].part_id == "Roue arrière.ldr"
        assert other.modified and other.active_model == other.main_model
        assert other.save_as(Path(document.path).with_name("renamed.mpd"))
        with File(other.path) as reopened:
            assert reopened.models[1].name == "Roue arrière.ldr"
            assert reopened.main_model.pieces[-1].part_id == "Roue arrière.ldr"
    assert get_current_file() == document and not document.modified
    assert main.pieces[-1].part_id == child.name == "B.ldr"


def check_model_collection():
    displayed = get_current_file()
    models = displayed.models
    root = displayed.main_model
    assert isinstance(models, leocad.ModelCollection)
    assert not hasattr(models, "clear")
    assert root in models and None not in models
    check_worker(lambda: len(models), lambda: models[0], lambda: models.add("Worker"))
    with check.assertRaises(ValueError):
        models.remove(root)
    with check.assertRaises(IndexError):
        _ = models[-2]
    with check.assertRaises(KeyError):
        _ = models["missing.ldr"]
    with check.assertRaises(TypeError):
        models.add(None)
    for name in ("", "bad\nname", "x" * 1024, root.name.upper()):
        with check.assertRaises(ValueError):
            models.add(name)
    assert not displayed.modified

    iterator = iter(models)
    pier = models.add("Pier")
    assert tuple(iterator) == (root,)
    assert displayed.modified and displayed.active_model == root
    assert pier == models["Pier.ldr"] == models[-1] and models[::-1] == (pier, root)
    brick = pier.pieces.add("3003.dat", color=1)
    pier.cameras.add(position=(50, -200, 80), target=(0, 0, 0))
    pier.lights.add(Light.Type.POINT, position=(0, 0, 100))
    instance = root.pieces.add(pier)
    copy = models.duplicate(pier, "Copy")
    assert copy == models[2] and copy != pier and displayed.active_model == root
    assert copy.pieces[0].color == 1 and len(copy.cameras) == len(copy.lights) == 1
    copy.pieces[0].color = 14
    assert brick.color == 1
    copy.name = "Other"
    assert models["Other.ldr"] == copy
    with check.assertRaises(KeyError):
        _ = models["Copy.ldr"]
    with pier.edit("Disallow structural changes"), File() as other:
        foreign = other.models.add("Pier")
        assert foreign not in models
        for change in (lambda: models.add("New"), lambda: models.remove(copy),
                       lambda: models.duplicate(root, "New")):
            with check.assertRaises(DocumentError):
                change()
        with check.assertRaises(ValueError):
            other.models.duplicate(root, "Foreign")
        with check.assertRaises(ValueError):
            other.models.remove(pier)
    assert models[:] == (root, pier, copy)
    models.remove(pier)
    assert pier not in models and instance.part_id == "Pier.ldr" and instance.submodel is None
    with check.assertRaises(ValueError):
        models.duplicate(root, "Pier")
    assert models[:] == (root, copy) and root.pieces[:] == (instance,)
    check_stale(brick)
    with check.assertRaises(InvalidHandleError):
        models.remove(pier)
    replacement = models.duplicate(copy, "Pier")
    assert replacement.pieces[0].color == 14
    replacement.name = "Replacement"
    assert instance.part_id == replacement.name and replacement != pier
    assert instance.submodel == replacement
    models.remove(root)
    assert displayed.main_model == displayed.active_model == copy
    check_stale(instance)


def check_model_name_cycles():
    path = Path(document.path).with_name("model-name-cycles.mpd")
    with File() as file:
        parent = file.main_model
        child = file.models.add("Child")
        brick = child.pieces.add("3001.dat")
        placement = parent.pieces.add(child)
        assert file.save_as(path)

        # A local definition takes precedence over the part when loading an MPD.
        for model in (child, parent):
            with check.assertRaisesRegex(ValueError, "circular reference"):
                model.name = "3001.DAT"
            with check.assertRaisesRegex(ValueError, "circular reference"):
                file.models.duplicate(model, "3001.dat")
        assert not file.modified and file.models[:] == (parent, child)
        assert placement.part_id == child.name == "Child.ldr" and brick.part_id == "3001.dat"

        # A rename survives rollback, which would restore the reference.
        with check.assertRaisesRegex(ValueError, "circular reference"):
            with child.edit("Remove brick"):
                child.pieces.remove(brick)
                parent.name = "3001.dat"
        assert child.pieces[0].part_id == "3001.dat" and not file.modified

        # Sharing the part name is legal until a new edge would close the cycle.
        other = file.models.add("3001.dat")
        with check.assertRaises(ValueError):
            other.pieces.add(parent)
        assert not other.pieces
        other.name = "3003.dat"
        assert file.save()
        with File(path) as reopened:
            assert reopened.models["3003.dat"].name == "3003.dat"
            assert reopened.models["Child.ldr"].pieces[0].part_id == "3001.dat"


def check_single_model_names():
    folder = Path(document.path).parent
    with File() as file:
        file.main_model.pieces.add("3001.dat")
        assert file.save_as(folder / "implicit.ldr")
        assert not Path(file.path).read_bytes().startswith(b"0 FILE ")
        with File(file.path) as reopened:
            assert reopened.main_model.name == "implicit.ldr"

        file.main_model.name = "Chosen"
        assert file.save_as(folder / "explicit.ldr")
        assert not file.modified
        with File(file.path) as reopened:
            assert reopened.main_model.name == "Chosen.ldr"
            assert reopened.main_model.pieces[0].part_id == "3001.dat"

    with File() as file:
        file.models.add("Promoted")
        file.models.remove(file.main_model)
        assert file.save_as(folder / "single.mpd")
        with File(file.path) as reopened:
            assert reopened.main_model.name == "Promoted.ldr"


def check_background_models():
    check_single_model_names()
    check_model_name_cycles()
    with File() as file:
        models = file.models
        main_model = file.main_model
        pier = models.add("Pier")
        pier.pieces.add("3003.dat", color=1)
        main_model.pieces.add(pier, position=(-40, 0, 0))
        main_model.pieces.add(pier, position=(40, 0, 0))
        models.remove(models.duplicate(pier, "Temporary"))
        assert get_current_file() == document and document.models[:] == snapshot
        assert file.save_as(Path(document.path).with_name("models.mpd"))
        with File(file.path) as saved:
            assert saved.models["Pier.ldr"].pieces[0].color == 1
            assert [p.part_id for p in saved.main_model.pieces] == ["Pier.ldr", "Pier.ldr"]
        foot = models.add("Foot")
        placement = pier.pieces.add(foot)
        models.remove(foot)
        assert file.save()
        with check.assertRaises(ValueError):
            models.duplicate(main_model, "Foot")
        assert not file.modified and models[:] == (main_model, pier)
        assert placement.part_id == "Foot.ldr"
        assert file.open(document.path)
        assert models[:] == file.models[:] and pier not in models
        models.remove(models["C.ldr"])
        models.add("Replacement")
        assert file.save_as(Path(document.path).with_name("replacement.mpd"))
        with File(file.path) as saved:
            assert [m.name for m in saved.models] == ["Main.ldr", "B.ldr", "Replacement.ldr"]
            assert not saved.models[-1].pieces
    with check.assertRaises(InvalidHandleError):
        len(models)


def check_collections():
    check_background_models()
    with File(document.path) as file:
        parent, model, other = file.models
        parts, cams, lamps = model.pieces, model.cameras, model.lights
        first, second = parts
        for collection, cls in ((parts, leocad.PieceCollection), (cams, leocad.CameraCollection),
                                (lamps, leocad.LightCollection)):
            assert isinstance(collection, cls)
            assert collection[-1] in collection and None not in collection
            assert collection[::-1] == tuple(collection)[::-1]
            with check.assertRaises(IndexError):
                _ = collection[len(collection)]
            with check.assertRaises(IndexError):
                _ = collection[-len(collection) - 1]
            with check.assertRaises(TypeError):
                collection[0] = collection[0]
            with check.assertRaises(ValueError):
                _ = collection[::0]
        with check.assertRaises(AttributeError):
            model.pieces = []
        check_worker(lambda: len(parts), lambda: cams[0], lambda: lamps.clear(),
                     lambda: parts.add("3001.dat"), lambda: parts.remove(first))
        for invalid in (
            lambda: parts.add("missing-brick.dat"), lambda: parts.add(parent),
            lambda: parts.add(model), lambda: parts.add(child), lambda: parts.add("3001.dat", step_show=0),
            lambda: parts.add("3001.dat", step_hide=1), lambda: parts.add("3001.dat", color=-1),
            lambda: parts.add("3001.dat", rotation=(0, 0, float("nan"))),
            lambda: cams.add(position=(0, 0, 0), target=(1, 2, 3), name=cams[0].name),
            lambda: cams.add(position=(0, 0, 0), target=(1, 2, 3), fov_degrees=180),
            lambda: lamps.add(Light.Type.SPOT, position=(1, 2, 3), color=(0, 2, 1)),
            lambda: lamps.add(Light.Type.AREA, position=(1, 2, 3), name='Bad"Name'),
            lambda: parts.remove(parent.pieces[0]), lambda: lamps.remove(light), lambda: cams.remove(camera),
        ):
            with check.assertRaises(ValueError):
                invalid()
        for invalid in (lambda: lamps.add("spot", position=(0, 0, 0)), lambda: cams.remove(first),
                        lambda: cams.add(position=(0, 0, 0), target=(1, 2, 3), projection="perspective"),
                        lambda: parts.add("3001.dat", step_show=True)):
            with check.assertRaises(TypeError):
                invalid()
        assert not file.modified and parts[:] == (first, second)
        model.current_step = 3
        model.set_selection([first, cams[0], lamps[0]], focus=cams[0])
        previous = tuple(model.selection)
        iterator = iter(parts)
        with model.edit("Populate scene"):
            a = parts.add("3001.dat", color=4, position=(1, 2, 3), rotation=(0, 0, 90), step_hide=7)
            b = parts.add("3002.dat", step_show=1)
            c = parts.add(other, step_show=3)
            cam = cams.add(position=(100, -100, 20), target=(1, 2, 3), name="Test camera",
                           projection=Camera.Projection.ORTHOGRAPHIC, fov_degrees=45)
            lamp = lamps.add(Light.Type.AREA, position=(0, 10, 20), rotation=(90, 0, 0),
                             color=(0.5, 1, 0.25), name="Test light")
        assert file.modified and tuple(iterator) == (first, second)
        assert tuple(model.selection) == previous and model.focus == cams[0]
        assert parts[-3:] == (b, a, c) and model.current_step == 3 and b.color == 16
        assert (a.step_show, a.step_hide, a.rotation) == (3, 7, (0, 0, 90))
        assert c.part_id == other.name and c in parts and c not in parent.pieces
        assert cam == cams[-1] and lamp == lamps[-1]
        assert file.save_as(Path(document.path).with_name("collections.mpd"))
        with File(file.path) as copy:
            saved = copy.models[1]
            brick, instance = saved.pieces[-2:]
            assert (brick.color, brick.step_show, brick.step_hide) == (4, 3, 7)
            assert brick.transform == a.transform and instance.part_id == other.name
            view, source = saved.cameras[-1], saved.lights[-1]
            assert view.name == cam.name and view.position == cam.position and view.target == cam.target
            assert view.projection is cam.projection and view.fov_degrees == 45
            assert source.name == lamp.name and source.type is lamp.type
            assert source.transform == lamp.transform and source.color == lamp.color

        with check.assertRaises(ValueError):
            with model.edit("Cancel"):
                cams.clear()
                lamps.clear()
                parts.remove(first)
                extra = parts.add("3001.dat")
                parts.add(parent)
        check_stale(*previous, extra)
        assert len(cams) == len(lamps) == 2 and model.focus == cams[0]
        assert selected_indices(model) == ([0], [0], [0]) and not file.modified
        assert a in parts and second in parts and first not in parts
        with check.assertRaises(InvalidHandleError):
            parts.remove(first)
        parts.remove(c)
        assert other in file.models and other.pieces[0].part_id == "3004.dat"
        check_stale(c)
        for item in parts:
            parts.remove(item)
        assert not parts and len(cams) == len(lamps) == 2
        assert model.focus == cams[0]
        cams.clear()
        lamps.clear()
        assert not cams and not lamps and model.focus is None
        assert file.save_as(Path(document.path).with_name("emptied.mpd"))
        with File(file.path) as copy:
            saved = copy.models[1]
            assert not saved.pieces and not saved.cameras and not saved.lights

        with check.assertRaises(ValueError):
            with parent.edit("Temporarily remove submodel"):
                parent.pieces.remove(parent.pieces[-1])
                parts.add(parent)
        assert parent.pieces[-1].part_id == model.name
    for collection in (parts, cams, lamps):
        with check.assertRaises(InvalidHandleError):
            len(collection)

    with File() as file:
        model = file.main_model
        model.pieces.clear()
        assert not file.modified
        a = model.pieces.add("3001.dat", step_show=3)
        b = model.pieces.add("3002.dat", step_show=1)
        c = model.pieces.add("3003.dat", step_show=3)
        assert model.pieces[:] == (b, a, c)
        a.step_show = 1
        assert model.pieces[:] == (b, a, c)
        cam = model.cameras.add(position=(10, 20, 30), target=(0, 0, 0))
        lamp = model.lights.add(Light.Type.SPOT, position=(1, 2, 3))
        assert cam.name and cam.projection is Camera.Projection.PERSPECTIVE and cam.fov_degrees == 30
        assert lamp.name and lamp.color == (1, 1, 1) and lamp.rotation == (0, 0, 0)


def selected_indices(model):
    return tuple([i for i, obj in enumerate(items) if obj.selected]
                 for items in (model.pieces, model.cameras, model.lights))


def check_light_writes():
    check_worker(lambda: setattr(light, "type", Light.Type.AREA),
                 lambda: setattr(light, "color", (0, 0, 0)),
                 lambda: setattr(light, "area_size_x", 1))
    with File(document.path) as file:
        model = file.models[1]
        lamp = model.lights[0]
        model.current_step = 3
        for prop, value in (("type", "area"), ("area_shape", Light.Type.SPOT),
                            ("cast_shadow", 0), ("color", (True, 1, 1)),
                            ("blender_power", False), ("povray_area_grid_x", 1.5)):
            with check.assertRaises(TypeError):
                setattr(lamp, prop, value)
        for prop, value in (("color", (-1, 0, 1)), ("color", (0, 1.1, 1)),
                            ("spot_cone_angle", 180), ("spot_penumbra_angle", -1),
                            ("area_size_x", -1), ("blender_angle", 181),
                            ("povray_power", float("nan")), ("povray_area_grid_x", 0),
                            ("povray_area_grid_y", 65), ("povray_area_grid_x", 2**100)):
            with check.assertRaises(ValueError):
                setattr(lamp, prop, value)
        original = lamp.transform
        with check.assertRaises(ValueError):
            with model.edit("Cancel light edits"):
                lamp.transform = rotated.transform
                lamp.type = Light.Type.AREA
                lamp.area_shape = Light.AreaShape.DISK
                lamp.color = (1, 2, 3)
        assert lamp.transform == original and lamp.type is Light.Type.SPOT
        assert lamp.area_shape is Light.AreaShape.RECTANGLE and not file.modified

        lamp.rotation = (90, 0, 0)
        assert lamp.rotation == (90, 0, 0)
        lamp.rotation_matrix = rotated.rotation_matrix
        lamp.position = (10, 20, 30)
        assert lamp.transform == rotated.transform
        lamp.spot_cone_angle = 55
        lamp.spot_penumbra_angle = 5
        lamp.povray_spot_tightness = 7
        for kind in Light.Type:
            lamp.type = kind
            assert lamp == model.lights[0] and lamp.type is kind
            assert lamp.transform == rotated.transform and lamp.name == "Key light"
        for shape in Light.AreaShape:
            lamp.area_shape = shape
            assert lamp.area_shape is shape
        assert (lamp.spot_cone_angle, lamp.spot_penumbra_angle, lamp.povray_spot_tightness) == (55, 5, 7)
        with model.edit("Key light", add_keys=True):
            lamp.transform = original
            lamp.color = (0, 0.5, 1)
            lamp.cast_shadow = False
            lamp.area_size_x, lamp.area_size_y = 12, 24
            lamp.blender_power, lamp.blender_radius, lamp.blender_angle = 42, 5, 90
            lamp.povray_power, lamp.povray_fade_distance, lamp.povray_fade_power = 3, 50, 2
            lamp.povray_area_grid_x, lamp.povray_area_grid_y = 1, 64
        assert not lamp.selected and lamp.transform == original
        assert file.save_as(Path(document.path).with_name("light-edits.mpd"))
        with File(file.path) as copy:
            saved = copy.models[1]
            restored = saved.lights[0]
            saved.current_step = 2
            assert restored.position == (10, 20, 30) and restored.color == (0.25, 0.5, 1)
            saved.current_step = 3
            assert restored.type is Light.Type.AREA and restored.area_shape is Light.AreaShape.ELLIPSE
            assert restored.transform == original and restored.color == (0, 0.5, 1)
            assert not restored.cast_shadow and (restored.area_size_x, restored.area_size_y) == (12, 24)
            assert (restored.blender_power, restored.blender_radius) == (42, 5)
            check.assertAlmostEqual(restored.blender_angle, 90, places=2)
            assert (restored.povray_power, restored.povray_fade_distance, restored.povray_fade_power) == (3, 50, 2)
            assert (restored.povray_area_grid_x, restored.povray_area_grid_y) == (1, 64)


def check_camera_writes():
    check_worker(lambda: setattr(camera, "position", (0, 0, 0)),
                 lambda: setattr(camera, "fov_degrees", 45),
                 lambda: setattr(camera, "projection", Camera.Projection.PERSPECTIVE))
    with File(document.path) as file:
        model = file.models[1]
        cam = model.cameras[0]
        model.current_step = 3
        for prop, value in (("projection", False), ("projection", "perspective"),
                            ("projection", Light.Type.SPOT), ("fov_degrees", True),
                            ("near_plane", "1"), ("target", (0, False, 0))):
            with check.assertRaises(TypeError):
                setattr(cam, prop, value)
        for prop, value in (
            ("target", (1, 2)), ("up", (float("inf"), 0, 0)),
            ("position", (0, float("nan"), 0)), ("fov_degrees", 0),
            ("fov_degrees", 180), ("near_plane", 0),
            ("far_plane", 0), ("far_plane", float("inf")),
        ):
            with check.assertRaises(ValueError):
                setattr(cam, prop, value)
        assert not file.modified

        with check.assertRaises(ValueError):
            with model.edit("Cancel camera edit", add_keys=True):
                cam.position = cam.target
                cam.up = (0, 0, 0)
                cam.projection = Camera.Projection.PERSPECTIVE
                cam.near_plane = 5
                cam.far_plane = 5
                assert cam.position == cam.target and cam.up == (0, 0, 0)
                assert cam.near_plane == cam.far_plane == 5
                cam.fov_degrees = 0
        assert cam.position == (30, -200, 100) and cam.projection is Camera.Projection.ORTHOGRAPHIC
        assert cam.near_plane == 25 and not file.modified

        model.set_selection([model.pieces[0]], focus=model.pieces[0])
        with model.edit("Frame camera", add_keys=True):
            cam.position = [40, -100, 30]
            cam.target = (40, 0, 0)
            cam.up = (2, 0, 0)
            cam.fov_degrees = 55
            cam.near_plane = 2
            cam.far_plane = 10000
            cam.projection = Camera.Projection.PERSPECTIVE
        assert model.focus == model.pieces[0] and not cam.selected
        assert model.pieces[0].position == (30, 0, 0)
        assert file.save_as(Path(document.path).with_name("camera-edits.mpd"))
        with File(file.path) as copy:
            saved = copy.models[1]
            view = saved.cameras[0]
            saved.current_step = 2
            assert view.position == (30, -200, 100) and view.target == (30, 0, 0)
            assert view.fov_degrees == 55 and view.projection is Camera.Projection.PERSPECTIVE
            assert (view.near_plane, view.far_plane) == (2, 10000)
            saved.current_step = 3
            assert view.position == (40, -100, 30) and view.target == (40, 0, 0)
            assert view.up == (1, 0, 0)


def check_piece_writes():
    check_worker(
        lambda: setattr(rotated, "part_id", "3002.dat"),
        lambda: setattr(rotated, "step_show", 2),
        lambda: setattr(rotated, "step_hide", 3),
        lambda: setattr(rotated, "rotation", (0, 0, 90)),
        lambda: setattr(rotated, "position", (1, 2, 3)),
        lambda: setattr(rotated, "transform", ()),
    )
    with File(document.path) as file:
        parent, model, other = file.models
        part, second = model.pieces
        original = part.transform
        reference = parent.pieces[-1]
        with check.assertRaises(RuntimeError):
            with parent.edit("Abort reference replacement"):
                reference.part_id = "3001.dat"
                with check.assertRaises(ValueError):
                    part.part_id = parent.name
                with model.edit("Temporary reference"):
                    part.part_id = other.name
                    with check.assertRaises(ValueError):
                        other.pieces[0].part_id = parent.name
                    raise RuntimeError()
        assert parent.pieces[-1] == reference and reference.part_id == model.name
        assert part.part_id == "3002.dat" and not file.modified

        for piece, angle in ((parent.pieces[0], 450), (other.pieces[0], 360)):
            transform = piece.transform
            piece.rotation = (0, 0, angle)
            assert piece.transform == transform and not file.modified

        with other.edit("Restore show step"):
            other.pieces[0].step_show = 2
            other.pieces[0].step_show = 1
        assert not file.modified

        assert part.part_id == "3002.dat"
        assert part.step_show == 1 and part.step_hide is None
        for value in ("", "missing-xyz.dat", "Main.ldr", "B.ldr", "x" * 256):
            with check.assertRaises(ValueError):
                part.part_id = value
        for prop, value in (
            ("part_id", 3001), ("step_show", False), ("step_hide", 1.5),
            ("position", (1, 2, True)), ("rotation", "xyz"),
            ("transform", None),
        ):
            with check.assertRaises(TypeError):
                setattr(part, prop, value)
        for prop, value in (
            ("step_show", 0), ("step_hide", 1), ("step_hide", -1),
            ("position", (0, 1)), ("position", (1, 2, float("inf"))),
            ("rotation", (0, float("nan"), 0)), ("rotation", (0, 1, 2, 3)),
            ("transform", original[:3]),
            ("transform", (*original[:3], (0, 0, 0, 0))),
            ("transform", ((1, 0, 0, 1), *original[1:])),
            ("transform", ((0, 0, 0, 0), *original[1:])),
            ("transform", ((2, 0, 0, 0), *original[1:])),
            ("rotation_matrix", ((1, 0, 0),) * 3),
        ):
            with check.assertRaises(ValueError):
                setattr(part, prop, value)
        assert part.transform == original and not file.modified
        with model.edit("Navigate"):
            model.current_step = 2
        assert not file.modified
        model.current_step = 1
        model.set_selection([part], focus=part)
        with check.assertRaises(RuntimeError):
            with model.edit("Rollback", add_keys=True):
                part.part_id = other.name
                assert part.part_id == other.name
                with check.assertRaises(ValueError):
                    other.pieces[0].part_id = model.name
                part.position = [11, 12, 13]
                part.rotation = (15, 30, 45)
                for angle, expected in zip(part.rotation, (15, 30, 45)):
                    check.assertAlmostEqual(angle, expected, places=4)
                basis = part.rotation_matrix
                part.rotation = tuple(angle - 360 for angle in part.rotation)
                assert part.rotation_matrix == basis
                part.step_show = 3
                assert tuple(model.pieces) == (second, part)
                second.focused = True
                raise RuntimeError()
        assert tuple(model.pieces) == (part, second) and model.focus == part
        assert tuple(model.selection) == (part,)
        assert part.part_id == "3002.dat" and part.transform == original
        assert part.step_show == 1 and not file.modified
        part.rotation_matrix = ((-1, 0, 0), (0, 1, 0), (0, 0, 1))
        assert part.transform[0][0] == -1 and part.position == (10, 0, 0)
        part.rotation_matrix = ((0, 0, -1.00001), (0, 1, 0), (1, 0, 0))
        assert part.rotation == (0, 90, 0)
        part.transform = original
        part.step_hide = 4
        with check.assertRaises(ValueError):
            part.step_show = 4
        part.step_hide = None
        assert part.step_hide is None
        model.current_step = 3
        with model.edit("Edit piece", add_keys=True):
            part.part_id = "3001.dat"
            part.color = 4
            part.step_show = 2
            part.step_hide = 5
            part.transform = rotated.transform
            part.position = (25, -5, 8)
        assert part == model.pieces[-1] and model.focus == part
        assert part.part_id == "3001.dat" and part.color == 4
        assert part.rotation == (0, 0, 90)
        assert part.position == (25, -5, 8)
        model.current_step = 4
        with model.edit("Key angles", add_keys=True):
            part.rotation = (0, 0, 180)
        assert part.position == (25, -5, 8)
        assert file.save_as(Path(document.path).with_name("piece-edits.mpd"))
        with File(file.path) as copy:
            saved = copy.models[1]
            brick = saved.pieces[-1]
            assert brick.part_id == "3001.dat" and brick.color == 4
            assert brick.step_show == 2 and brick.step_hide == 5
            for step, position, yaw in (
                (1, (10, 0, 0), 0), (2, (30, 0, 0), 90),
                (3, (25, -5, 8), 90), (4, (25, -5, 8), 180),
            ):
                saved.current_step = step
                assert brick.position == position, (step, brick.position)
                check.assertAlmostEqual(brick.rotation[2], yaw, places=3)
    assert not document.modified and main.pieces[0] == rotated


def check_selection_api():
    model = child
    piece, other_piece = model.pieces
    camera = model.cameras[0]
    light = model.lights[0]
    original_selection = tuple(model.selection)
    original_focus = model.focus
    assert isinstance(original_selection, tuple)
    assert all(not obj.selected for obj in (piece, other_piece, camera, light))
    assert original_focus is None
    assert not document.modified

    try:
        model.selection.add(piece)
        model.selection.add(camera)
        model.selection.add(light)
        model.selection.add(piece)
        assert tuple(model.selection) == (piece, camera, light)
        assert len(model.selection) == 3 and piece in model.selection
        assert piece.selected and camera.selected and light.selected
        assert not document.modified

        piece.focused = True
        assert model.focus == piece and piece.focused and piece.selected
        camera.focused = True
        assert model.focus == camera and camera.focused and not piece.focused
        assert piece.selected and camera.selected
        camera.focused = False
        assert model.focus is None and camera.selected
        model.selection.discard(camera)
        assert camera not in model.selection and model.focus is None

        model.set_selection((piece, camera), focus=camera)
        assert tuple(model.selection) == (piece, camera)
        assert model.focus == camera and camera.focused
        assert camera in model.selection

        model.selection = (piece, camera)
        assert tuple(model.selection) == (piece, camera) and model.focus == camera
        model.selection = (piece,)
        assert tuple(model.selection) == (piece,) and model.focus is None
        model.set_selection((piece, camera), focus=camera)

        before_invalid = tuple(model.selection)

        class BrokenIterable:
            def __iter__(self):
                raise LookupError("iteration failed")

        def broken_generator():
            yield light
            raise RuntimeError("generator failed")

        with check.assertRaisesRegex(LookupError, "iteration failed"):
            model.selection = BrokenIterable()
        with check.assertRaisesRegex(RuntimeError, "generator failed"):
            model.set_selection(broken_generator())
        with check.assertRaises(TypeError):
            model.selection = 1
        with check.assertRaises(ValueError):
            model.set_selection((piece, rotated), focus=piece)
        with check.assertRaises(TypeError):
            model.set_selection((piece, object()), focus=piece)
        with check.assertRaises(ValueError):
            model.selection = (piece, rotated)
        with check.assertRaises(TypeError):
            model.selection = (piece, object())
        with check.assertRaises(TypeError):
            model.selection.add(object())
        with check.assertRaises(TypeError):
            piece.selected = 1
        with check.assertRaises(TypeError):
            camera.focused = None
        with check.assertRaises(AttributeError):
            model.focus = piece
        assert tuple(model.selection) == before_invalid and model.focus == camera

        iterations = []

        def worker_items():
            iterations.append(True)
            yield light

        check_worker(
            lambda: model.set_selection(worker_items()),
            lambda: setattr(model, "selection", worker_items()),
            lambda: model.selection,
            lambda: len(model.selection),
            lambda: model.selection.add(light),
            lambda: model.selection.discard(light),
            model.selection.clear,
            lambda: setattr(model, "selection", (piece,)),
            lambda: model.set_selection((piece,), focus=piece),
            lambda: piece.selected,
            lambda: setattr(piece, "focused", True),
            lambda: model.focus,
        )

        assert not iterations

        before_rollback = tuple(model.selection)
        before_rollback_focus = model.focus
        with check.assertRaises(RuntimeError):
            with model.edit("Selection rollback"):
                model.selection.clear()
                light.focused = True
                raise RuntimeError("rollback selection")
        assert tuple(model.selection) == before_rollback
        assert model.focus == before_rollback_focus

        model.selection.clear()
        assert not tuple(model.selection) and model.focus is None
        assert not document.modified

        with File(document.path) as background:
            background_model = background.models[1]
            background_piece = background_model.pieces[0]
            background_model.selection.add(background_piece)
            assert background_piece in background_model.selection
            assert background_piece.selected and not background.modified
            assert not piece.selected
        with check.assertRaises(InvalidHandleError):
            model.selection.add(background_piece)
        with check.assertRaises(InvalidHandleError):
            model.selection = (camera, background_piece)
        assert not model.selection

        path = Path(document.path).with_name("grouped.ldr")
        path.write_text("0 Grouped\n0 !LEOCAD GROUP BEGIN Pair\n"
                        "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
                        "0 !LEOCAD GROUP BEGIN Nested\n"
                        "1 1 80 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"
                        "0 !LEOCAD GROUP END\n0 !LEOCAD GROUP END\n")
        with File(path) as grouped:
            target = grouped.main_model
            first, second = target.pieces
            selection = target.selection
            target.selection = (first, first)
            assert tuple(selection) == (first, second)
            selection.clear()
            with target.edit("Select group"):
                selection.add(second)
                second.focused = True
            assert tuple(selection) == (first, second) and not grouped.modified
            target.selection = (first,)
            assert target.focus == second
            first.selected = False
            assert not selection and target.focus is None
            first.focused = True
            assert tuple(selection) == (first, second) and target.focus == first
            selection.discard(second)
            assert not selection and target.focus is None
            target.set_selection([], focus=second)
            assert tuple(selection) == (first, second) and target.focus == second
            with check.assertRaises(RuntimeError):
                with target.edit("Cancel deselection"):
                    selection.discard(first)
                    assert not selection and target.focus is None
                    raise RuntimeError("cancel")
            assert tuple(selection) == (first, second) and target.focus == second
            second.focused = False
            assert tuple(selection) == (first, second) and target.focus is None
            selection.clear()
            second.selected = True
            assert tuple(selection) == (first, second) and not grouped.modified

            def reload_during_iteration():
                yield first
                assert grouped.open(path)

            with check.assertRaises(InvalidHandleError):
                target.selection = reload_during_iteration()
            assert not grouped.main_model.selection
    finally:
        model.set_selection(original_selection, focus=original_focus)


def check_add_keys():
    original = leocad.get_add_keys()

    try:
        assert original is False
        check_worker(leocad.get_add_keys, lambda: leocad.set_add_keys(True),
                     lambda: main.edit("worker", add_keys=True))

        for value in (0, 1, "true"):
            with check.assertRaises(TypeError):
                leocad.set_add_keys(value)
            with check.assertRaises(TypeError):
                main.edit("invalid override", add_keys=value)
        with check.assertRaises(TypeError):
            leocad.set_add_keys(None)

        leocad.set_add_keys(True)
        assert leocad.get_add_keys() is True
        with File(document.path) as background:
            assert leocad.set_current_file(background)
            assert leocad.get_current_file() == background and leocad.get_add_keys() is True
            assert leocad.set_current_file(document)
            assert leocad.get_current_file() == document and leocad.get_add_keys() is True
        with main.edit("inherit global"):
            pass
        with main.edit("inherit None", add_keys=None):
            pass
        with main.edit("local off", add_keys=False):
            assert leocad.get_add_keys() is True
        assert leocad.get_add_keys() is True

        leocad.set_add_keys(False)
        with main.edit("local on", add_keys=True):
            assert leocad.get_add_keys() is False
        assert leocad.get_add_keys() is False

        with File(document.path) as background:
            with background.models[1].edit("background override", add_keys=True):
                assert leocad.get_add_keys() is False

        with check.assertRaises(RuntimeError):
            with main.edit("global survives rollback", add_keys=True):
                leocad.set_add_keys(True)
                raise RuntimeError("cancel")
        assert leocad.get_add_keys() is True
    finally:
        leocad.set_add_keys(original)


def check_invalid_edits():
    for value in (-1, 98765432, 2**32, 2**32 + 4, 2**32 + 14, 2**100):
        with check.assertRaises(ValueError):
            rotated.color = value
        assert rotated.color == 4 and not document.modified
    for value in (True, 4.0, "4", None):
        with check.assertRaises(TypeError):
            rotated.color = value
    for value in ("", "  ", " space", "a\nb", "a\rb", "a\0b"):
        with check.assertRaises(ValueError):
            camera.name = value
        with check.assertRaises(ValueError):
            light.name = value
        with check.assertRaises(ValueError):
            main.edit(value)
    with check.assertRaises(ValueError):
        light.name = 'a"b'
    with check.assertRaises(TypeError):
        camera.name = b"wrong"
    with check.assertRaises(TypeError):
        light.name = None
    with check.assertRaises(TypeError):
        main.edit(1)

    names = Path(document.path).with_name("names.ldr")
    names.write_text(
        "0 Names\n"
        "0 !LEOCAD CAMERA NAME First\n0 !LEOCAD CAMERA NAME Second\n"
        "0 !LEOCAD LIGHT TYPE POINT NAME First\n0 !LEOCAD LIGHT TYPE POINT NAME Second\n",
        encoding="utf-8",
    )
    with File(names) as file:
        model = file.main_model
        for first, second in (model.cameras, model.lights):
            first.name = first.name
            assert not file.modified
            with check.assertRaises(ValueError):
                first.name = second.name
            assert first.name == "First" and not file.modified

    ctx = main.edit("worker")
    check_worker(
        lambda: setattr(rotated, "color", 14),
        lambda: setattr(camera, "name", "Worker"),
        lambda: setattr(light, "name", "Worker"),
        lambda: main.edit("Worker"), ctx.__enter__,
    )
    assert not document.modified


def check_edit_guards():
    alias = get_current_file()
    source = Path(document.path)
    dest = source.with_name("blocked.mpd")
    other = twin.main_model
    assert other.name == main.name and other != main
    with main.edit("guards") as result:
        assert result is None
        for operation in (
            lambda: main.edit("nested").__enter__(),
            lambda: alias.main_model.edit("alias").__enter__(),
            lambda: set_current_file(twin),
            lambda: set_current_file(alias),
            leocad.new_file, lambda: leocad.open_file(source),
            leocad.save_file, lambda: leocad.save_file_as(dest),
            lambda: alias.open(source), alias.save, lambda: alias.save_as(dest),
            leocad.exit,
        ):
            with check.assertRaises(DocumentError):
                operation()
        with File(source) as unrelated:
            assert unrelated.save_as(source.with_name("unrelated.mpd"))
            assert unrelated.save()
            assert unrelated.open(source)
        with twin.models[1].edit("background child"):
            for operation in (
                lambda: twin.open(source), twin.save, lambda: twin.save_as(dest),
                twin.close, lambda: twin.__exit__(None, None, None),
            ):
                with check.assertRaises(DocumentError):
                    operation()
        with check.assertRaises(DocumentError):
            leocad.exit()
    assert get_current_file() == alias and not dest.exists()
    assert not document.modified and not twin.modified

    with twin.main_model.edit("only background"):
        with check.assertRaises(DocumentError):
            leocad.new_file()
        with check.assertRaises(DocumentError):
            leocad.exit()
        with File() as unrelated:
            assert unrelated.save_as(source.with_name("new.ldr"))

    with File(source) as displayed:
        assert set_current_file(displayed)
        with twin.models[1].edit("unrelated background"):
            assert leocad.save_file_as(source.with_name("displayed.mpd"))
            assert leocad.save_file()
            assert displayed.open(source)
        assert set_current_file(alias)

    class EnterOnConversion:
        def __fspath__(self):
            context.__enter__()
            return str(source)

    for operation in (alias.open, alias.save_as, leocad.open_file, leocad.save_file_as):
        context = main.edit("path conversion")
        with check.assertRaises(DocumentError):
            operation(EnterOnConversion())
        context.__exit__(None, None, None)

    # A retained context cannot end a later group on the same model.
    with main.edit("later"):
        with check.assertRaises(DocumentError):
            context.__exit__(None, None, None)
        with check.assertRaises(DocumentError):
            alias.save()


def check_independent_edits():
    other = twin.main_model
    brick = other.pieces[0]
    with check.assertRaises(SystemExit):
        with main.edit("outer"), child.edit("child"), other.edit("other"):
            rotated.color = 1
            camera.name = "Temporary"
            brick.color = 14
            raise SystemExit(2)
    assert (rotated.color, camera.name, brick.color) == (4, "Detail", 4)
    assert not document.modified and not twin.modified

    # Exiting a group commits only that model. A later outer failure cannot
    # undo either a completed inner group or an unrelated standalone action.
    with check.assertRaises(ValueError):
        with main.edit("outer"):
            rotated.color = 14
            with child.edit("inner"):
                camera.name = "Inner"
                light.name = "Fill"
            brick.color = 2
            rotated.color = -1
    assert rotated.color == 4 and camera.name == "Inner" and light.name == "Fill"
    assert brick.color == 2 and document.modified and twin.modified


def check_parallel_groups():
    other = twin.main_model
    with main.edit("First model"), other.edit("Second model"):
        rotated.color = 1
        other.pieces[0].color = 2
        document.main_model.pieces[0].color = 14
        twin.main_model.pieces[0].color = 1
    assert rotated.color == 14 and other.pieces[0].color == 1

    # The runtime retains entered contexts, including their last file owner.
    temporary = File(document.path)
    model = temporary.main_model
    with model.edit("keep alive"):
        del temporary
        model.pieces[0].color = 1
    with check.assertRaises(InvalidHandleError):
        _ = model.name


def check_failed_edits():
    assert not document.modified
    rotated.color = 4
    with main.edit("empty"):
        pass
    with main.edit("unchanged"):
        rotated.color = 1
        rotated.color = 4
    with check.assertRaises(ValueError):
        with main.edit("invalid second write"):
            rotated.color = 14
            rotated.color = -1
    assert rotated.color == 4
    for error in (RuntimeError, SystemExit):
        with check.assertRaises(error):
            with child.edit("rollback", add_keys=True):
                pieces[0].color = 4
                camera.name = "Top"
                light.name = "Spot"
                assert (camera.name, light.name) == ("Top", "Spot")
                raise error()
        assert (pieces[0].color, camera.name, light.name) == (1, "Detail", "Key light")
    assert not document.modified


def check_background_edits():
    model = twin.models[1]
    with model.edit("background"):
        model.pieces[0].color = 16
        model.cameras[0].name = "Vue arrière"
        model.lights[0].name = "Fill light"
    assert twin.modified and not document.modified
    with check.assertRaises(SystemExit):
        with model.edit("preserve unsaved changes"):
            model.lights[0].name = "Temporary"
            raise SystemExit(3)
    assert twin.modified and model.lights[0].name == "Fill light"
    assert twin.save_as(Path(document.path).with_name("edited.mpd"))
    assert not twin.modified
    with File(twin.path) as reopened:
        saved = reopened.models[1]
        assert saved.pieces[0].color == 16
        assert saved.cameras[0].name == "Vue arrière"
        assert saved.lights[0].name == "Fill light"
        stale = saved.pieces[0]
        context = saved.edit("expired")
    for prop, value in (
        ("color", 4), ("part_id", "3001.dat"), ("step_show", 1),
        ("step_hide", None), ("position", (0, 0, 0)),
        ("rotation", (0, 0, 0)), ("transform", rotated.transform),
    ):
        with check.assertRaises(InvalidHandleError):
            setattr(stale, prop, value)
    with check.assertRaises(InvalidHandleError):
        context.__enter__()


def check_step(step):
    assert child.current_step == step
    assert pieces == tuple(child.pieces)
    assert camera == child.cameras[0] and light == child.lights[0]
    x = 10 if step == 1 else 30
    assert pieces[0].position == (x, 0, 0)
    identity = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
    expected = identity if step == 1 else rotated.rotation_matrix
    assert pieces[0].rotation_matrix == expected
    assert pieces[0].rotation_matrix == tuple(row[:3] for row in pieces[0].transform[:3])
    assert pieces[0].transform[3] == (x, 0, 0, 1)
    assert camera.position == (x, -200, 100)
    assert camera.target == (x, 0, 0)
    assert light.position == (40 + step * 10, -100, 150)
    assert light.color == ((1, 0.5, 0.25) if step == 1 else (0.25, 0.5, 1))


def print_scene():
    print(json.dumps([
        rotated.part_id, rotated.color, rotated.transform,
        pieces[0].position, camera.name, camera.position, camera.target,
        camera.up, camera.fov_degrees, camera.projection, light.name,
        light.type, light.position, light.color,
    ]))


def check_stale(*objects):
    for obj in objects:
        with check.assertRaises(InvalidHandleError):
            _ = obj.position


def check_deleted():
    assert tuple(child.pieces) == (pieces[1],)
    assert not child.cameras and not child.lights
    check_stale(pieces[0], camera, light)


def check_undo():
    global restored
    restored = child.pieces[0], child.cameras[0], child.lights[0]
    assert child.pieces[1] == pieces[1]
    assert restored[0].part_id == "3002.dat"
    assert restored[1].name == "Detail" and restored[2].name == "Key light"
    for new, old in zip(restored, (pieces[0], camera, light)):
        assert new != old
    check_stale(pieces[0], camera, light)


def check_redo():
    check_deleted()
    check_stale(*restored)


def check_transfer():
    check_stale(rotated)
    moved = child.pieces[-1]
    assert moved.part_id == "3001.dat" and moved != rotated


def check_selection():
    assert get_current_file() == document
    assert document.models[:] == snapshot
    assert document.active_model == child != document.main_model
    assert document.active_model in document.models
    assert document.modified


def check_model_list():
    check_stale(removed_piece)
    assert len(snapshot) == 3
    assert main.name == "Renamed.ldr"
    assert document.models[:] == (child, main)
    assert document.main_model == child
    assert document.active_model in document.models
    with check.assertRaises(InvalidHandleError):
        _ = removed.name


def check_reload():
    assert alias == document and alias.main_model == document.main_model
    check_stale(rotated, *pieces, camera, light, removed_piece)
    assert get_current_file() == document
    assert document.models[:] == (document.active_model,)
    assert document.main_model.name == "single.ldr"
    assert document.main_model not in snapshot
    for model in snapshot:
        with check.assertRaises(InvalidHandleError):
            _ = model.current_step
        with check.assertRaises(InvalidHandleError):
            model.name = "Expired"
        with check.assertRaises(InvalidHandleError):
            model.current_step = 2


def check_replacement():
    global retained_model, retained_piece
    retained_model = alias.main_model
    retained_piece = retained_model.pieces[0]
    assert get_current_file() != document
    assert get_current_file().path is None
    assert document.models
    if document.path.endswith(".mpd"):
        assert document.main_model.name == "Main.ldr"


def check_closed():
    for handle in (document, alias):
        with check.assertRaises(InvalidHandleError):
            _ = handle.models
    with check.assertRaises(InvalidHandleError):
        _ = retained_model.name
    check_stale(retained_piece)


def capture_orphan():
    global orphan
    orphan = get_current_file().main_model


def check_orphan():
    with check.assertRaises(InvalidHandleError):
        _ = orphan.name


def capture_scene():
    global old_model, old_piece
    old_model = get_current_file().main_model
    old_piece = old_model.pieces[0]


def check_scene_expired():
    with check.assertRaises(InvalidHandleError):
        _ = old_model.name
    check_stale(old_piece)


def capture_worker_file():
    global worker_file
    worker_file = get_current_file()
    capture_scene()


def release_on_worker():
    assert old_model.name and old_piece.part_id

    def release():
        global worker_file
        del worker_file

    worker = Thread(target=release)
    worker.start()
    worker.join()
    check_scene_expired()


class CallbackPath:
    def __init__(self, callback, path):
        self.callback = callback
        self.path = path

    def __fspath__(self):
        self.callback()
        return self.path


def check_background():
    source = Path(document.path)
    folder = source.parent
    empty = File()
    assert empty != document and empty != File()
    assert empty.path is None and not empty.modified
    assert empty.models[:] == (empty.main_model,) == (empty.active_model,)
    assert not empty.main_model.pieces
    with check.assertRaises(TypeError):
        File.open(source)
    with check.assertRaises(TypeError):
        empty.open()
    with check.assertRaises(TypeError):
        set_current_file(None)
    with check.assertRaises(DocumentError):
        document.close()
    with check.assertRaisesRegex(DocumentError, "save_as"):
        empty.save()
    with check.assertRaises(DocumentError):
        File(folder / "invalid.ldr")
    with check.assertRaises(DocumentError):
        File(folder / "missing.ldr")

    include = "1 16 0 0 0 1 0 0 0 1 0 0 0 1 "
    cycle = folder / "cycle.mpd"
    cycle.write_text(f"0 FILE Main.ldr\n{include}3001.dat\n0 FILE 3001.dat\n{include}3001.dat\n")
    with check.assertRaisesRegex(DocumentError, "3001.dat.*circular reference"):
        File(cycle)
    original = empty.main_model
    cycle.write_text(f"0 FILE A.ldr\n{include}B.ldr\n0 FILE B.ldr\n{include}A.ldr\n")
    with check.assertRaisesRegex(DocumentError, "circular reference"):
        empty.open(cycle)
    assert empty.main_model == original and empty.path is None and not empty.modified

    for operation in (File, empty.open, empty.save_as, leocad.open_file, leocad.save_file_as):
        for path in (None, 123, b"file.ldr", CallbackPath(lambda: None, b"x"),
                     CallbackPath(lambda: None, 42)):
            with check.assertRaises(TypeError):
                operation(path)
        for path in ("", "bad\0file", CallbackPath(lambda: None, "bad\0file")):
            with check.assertRaises(ValueError):
                operation(path)
        with check.assertRaises(ZeroDivisionError):
            operation(CallbackPath(lambda: 1 / 0, "unused.ldr"))

    touched = []
    worker_path = CallbackPath(lambda: touched.append(True), str(source))
    check_worker(File, lambda: File(worker_path), lambda: set_current_file(empty),
                 leocad.new_file, lambda: leocad.open_file(worker_path),
                 leocad.save_file, lambda: leocad.save_file_as(worker_path),
                 lambda: empty.open(worker_path), empty.save, lambda: empty.save_as(worker_path),
                 empty.close, empty.__enter__, lambda: empty.__exit__(None, None, None))
    assert not touched
    assert empty.close() is None and empty.close() is None

    for method in ("open", "save_as"):
        target = File()
        child = target.main_model
        destination = folder / "never.ldr"
        path = source if method == "open" else destination
        with check.assertRaises(InvalidHandleError):
            getattr(target, method)(CallbackPath(target.close, str(path)))
        with check.assertRaises(InvalidHandleError):
            _ = child.name
        assert not destination.exists()

    decoy = folder / "decoy"
    decoy.mkdir()
    (decoy / source.name).write_text("0 Decoy\n")
    copy = Path("複製.mpd")
    (decoy / copy).write_text("decoy")
    previous = Path.cwd()
    try:
        os.chdir(folder)
        first = File(path=source.name)
        second = File()
        replace = second.open
        assert replace(path=Path(source.name)) is True
        assert first != second != document and first != document
        assert first.main_model != second.main_model != main
        assert first.main_model.name == second.main_model.name == main.name
        assert Path(first.path).is_absolute() and Path(second.path).samefile(source)
        model = first.main_model
        piece = model.pieces[0]
        assert first.save_as(path=copy) is True
        os.chdir(decoy)
        assert first.save() is True and Path(first.path).samefile(folder / copy)
        assert copy.read_text() == "decoy"
        assert model == first.main_model and piece == model.pieces[0]
        with check.assertRaises(DocumentError):
            first.save_as("missing/output.mpd")
        with check.assertRaises(DocumentError):
            first.open(folder / "invalid.ldr")
        assert Path(first.path).samefile(folder / copy) and first.main_model == model
        assert second.main_model.name == "Main.ldr"
        assert first.open(str(source)) is True
        check_stale(piece)
        with check.assertRaises(InvalidHandleError):
            _ = model.name
        first.close()
        second.close()
    finally:
        os.chdir(previous)

    with check.assertRaisesRegex(ValueError, "propagated"):
        with File(source) as batch:
            assert batch.__enter__() is batch
            part = batch.main_model.pieces[0]
            raise ValueError("propagated")
    check_stale(part)
    with check.assertRaises(InvalidHandleError):
        _ = batch.title
    with File() as new:
        new.close()
    with check.assertRaises(InvalidHandleError):
        new.__enter__()
    orphan = File(source).main_model
    with check.assertRaises(InvalidHandleError):
        _ = orphan.name
    assert get_current_file() == document and document.main_model == main


def check_window_commands():
    source = Path(document.path)
    folder = source.parent
    created = leocad.new_file()
    assert created == get_current_file() and created != document
    assert created.path is None and created.models[:] == (created.main_model,)
    created_model = created.main_model
    previous = Path.cwd()
    try:
        os.chdir(folder)
        assert leocad.save_file_as(path=Path("新建.ldr")) is True
        assert Path(created.path).samefile(folder / "新建.ldr")
        assert created.main_model == created_model
        with check.assertRaises(DocumentError):
            leocad.save_file_as("missing/copy.ldr")
        assert Path(created.path).samefile(folder / "新建.ldr")
        os.chdir(folder / "decoy")
        assert leocad.save_file() is True
        assert not Path("新建.ldr").exists()
        os.chdir(folder)
        for name in ("invalid.ldr", "missing.ldr", "cycle.mpd"):
            with check.assertRaises(DocumentError):
                leocad.open_file(name)
            assert get_current_file() == created and created_model.name
        loaded = leocad.open_file(path=Path(source.name))
        assert loaded == get_current_file() and loaded != document
        assert loaded.models[1].name == child.name and document.models[:] == snapshot
        assert loaded.main_model != main and created.main_model == created_model
        os.chdir(folder / "decoy")
        assert Path(loaded.path).samefile(source)
    finally:
        os.chdir(previous)

    for operation in (leocad.open_file, leocad.save_file_as):
        destination = folder / "redirected.ldr"
        path = source if operation == leocad.open_file else destination
        with check.assertRaises(DocumentError):
            operation(CallbackPath(lambda: set_current_file(created), str(path)))
        assert get_current_file() == created and created.main_model == created_model
        assert not destination.exists()
        assert set_current_file(loaded) is True

    assert set_current_file(document) is True
    assert main.name and created_model.name
    created.close()
    loaded.close()


def prepare_same_path():
    global outgoing
    outgoing = leocad.new_file()
    assert outgoing == get_current_file()
    assert leocad.save_file_as(Path(document.path).with_name("same.ldr")) is True


def check_reopened(reopened):
    assert reopened == get_current_file() and reopened != outgoing
    assert not outgoing.modified and outgoing.main_model.name
    assert set_current_file(document) is True
    outgoing.close()
    reopened.close()


def check_switches():
    source = Path(document.path)
    with File(source) as target:
        assert set_current_file(document=target) is True
        alias = get_current_file()
        assert target == alias and target is not alias
        assert set_current_file(alias) is True
    assert get_current_file() == target and target.main_model.name
    old = target.models[1]
    stale = old.pieces[0], old.cameras[0], old.lights[0]
    with check.assertRaises(DocumentError):
        alias.open(source.with_name("invalid.ldr"))
    assert target.models[1] == old and stale[0].part_id
    assert alias.save_as(source.with_name("active.mpd")) is True
    assert target.save() is True and target.models[1] == old and stale[1].name
    assert alias.open(source) is True
    assert get_current_file() == target == alias and target.models[1] != old
    with check.assertRaises(InvalidHandleError):
        _ = old.name
    check_stale(*stale)
    retained = alias.main_model
    assert set_current_file(document) is True
    assert document.main_model == main and retained.name
    assert target.open(source.with_name("single.ldr")) is True
    assert alias.main_model.name == "single.ldr" and get_current_file() == document
    with check.assertRaises(InvalidHandleError):
        _ = retained.name
    assert alias.close() is None and target.close() is None and target == alias
    for call in (lambda: set_current_file(alias), lambda: target.title, target.save,
                 lambda: alias.save_as(source), lambda: target.open(source)):
        with check.assertRaises(InvalidHandleError):
            call()
    assert get_current_file() == document


def check_cancel(gui):
    assert document.modified and set_current_file(document) is True
    for call, cancelled in (
        (lambda: set_current_file(untitled), False),
        (lambda: document.open(document.path), False),
        (leocad.new_file, None),
        (lambda: leocad.open_file(document.path), None),
    ):
        if gui:
            assert call() is cancelled
        else:
            with check.assertRaises(DocumentError):
                call()
        assert get_current_file() == document and document.modified
        assert document.models[:] == snapshot and main.name


def check_discard_switch():
    assert set_current_file(untitled) is True
    assert get_current_file() == untitled and document.modified
    with check.assertRaises(DocumentError):
        document.open(document.path)
    assert document.modified and document.models[:] == snapshot
    assert set_current_file(document) is True
    assert document.modified and document.active_model == child
