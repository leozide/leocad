"""Checks run in one persistent namespace across native document changes."""

import json
from threading import Thread
from unittest import TestCase

from leocad import Camera, File, InvalidHandleError, Light, Model, Piece, get_current_file

check = TestCase()
assert get_current_file() is None
assert not hasattr(File, "current")
for cls in (File, Model, Piece, Camera, Light):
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
    assert original.pieces == original.cameras == original.lights == ()
    with check.assertRaises(AttributeError):
        untitled.path = "other.ldr"
    with check.assertRaises(AttributeError):
        original.name = "renamed.ldr"

    check_worker(get_current_file, lambda: untitled.models, lambda: original.name)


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
    assert untitled.models == (original,)
    document = get_current_file()
    assert document != untitled
    assert document.path.endswith("模型.mpd")
    assert document.title == "模型.mpd"
    assert not document.modified
    snapshot = document.models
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
    assert (rotated.color_code, second.color_code) == (4, 14)
    assert reference.part_id == child.name and reference.color_code == 16
    assert rotated.position == (10, 20, 30)
    assert rotated.rotation == ((0, 1, 0), (-1, 0, 0), (0, 0, 1))
    with check.assertRaises(AttributeError):
        rotated.rotation = rotated.rotation
    assert rotated.transform == (
        (0, 1, 0, 0),
        (-1, 0, 0, 0),
        (0, 0, 1, 0),
        (10, 20, 30, 1),
    )
    assert main.cameras == main.lights == ()
    pieces = child.pieces
    (camera,) = child.cameras
    (light,) = child.lights
    (removed_piece,) = removed.pieces
    assert isinstance(pieces[0], Piece) and len(pieces) == 2
    assert isinstance(camera, Camera) and camera.orthographic
    assert camera.name == "Detail" and camera.fov_degrees == 42
    assert camera.up == (0, 0, 1)
    assert isinstance(light, Light) and light.type == "spot"
    assert light.name == "Key light"
    for collection in (child.pieces, child.cameras, child.lights):
        assert isinstance(collection, tuple)
    with check.assertRaises(AttributeError):
        pieces[0].color_code = 2
    with check.assertRaises(AttributeError):
        camera.name = "Other"
    with check.assertRaises(AttributeError):
        light.position = (0, 0, 0)
    check_worker(
        lambda: child.pieces,
        lambda: rotated.part_id,
        lambda: camera.target,
        lambda: light.color,
    )
    check_step(1)


def check_step(step):
    assert child.current_step == step
    assert pieces == child.pieces
    assert camera == child.cameras[0] and light == child.lights[0]
    x = 10 if step == 1 else 30
    assert pieces[0].position == (x, 0, 0)
    identity = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
    assert pieces[0].rotation == (identity if step == 1 else rotated.rotation)
    assert pieces[0].rotation == tuple(row[:3] for row in pieces[0].transform[:3])
    assert pieces[0].transform[3] == (x, 0, 0, 1)
    assert camera.position == (x, -200, 100)
    assert camera.target == (x, 0, 0)
    assert light.position == (40 + step * 10, -100, 150)
    assert light.color == ((1, 0.5, 0.25) if step == 1 else (0.25, 0.5, 1))


def print_scene():
    print(json.dumps([
        rotated.part_id, rotated.color_code, rotated.transform,
        pieces[0].position, camera.name, camera.position, camera.target,
        camera.up, camera.fov_degrees, camera.orthographic, light.name,
        light.type, light.position, light.color,
    ]))


def check_stale(*objects):
    for obj in objects:
        with check.assertRaises(InvalidHandleError):
            _ = obj.position


def check_deleted():
    assert child.pieces == (pieces[1],)
    assert child.cameras == child.lights == ()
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
    assert document.models == snapshot
    assert document.active_model == child != document.main_model
    assert document.active_model in document.models
    assert document.modified


def check_model_list():
    check_stale(removed_piece)
    assert len(snapshot) == 3
    assert main.name == "Renamed.ldr"
    assert document.models == (child, main)
    assert document.main_model == child
    assert document.active_model in document.models
    with check.assertRaises(InvalidHandleError):
        _ = removed.name


def check_reload():
    assert alias == document and alias.main_model == document.main_model
    check_stale(rotated, *pieces, camera, light, removed_piece)
    assert get_current_file() == document
    assert document.models == (document.active_model,)
    assert document.main_model.name == "single.ldr"
    assert document.main_model not in snapshot
    for model in snapshot:
        with check.assertRaises(InvalidHandleError):
            _ = model.current_step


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
