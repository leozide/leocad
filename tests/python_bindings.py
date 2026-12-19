"""Checks run in one persistent namespace across native document changes."""

from threading import Thread
from unittest import TestCase

from leocad import File, InvalidHandleError, Model

check = TestCase()
assert File.current() is None
assert isinstance(File.__dict__["current"], classmethod)
for cls in (File, Model):
    with check.assertRaises(TypeError):
        cls()


def check_untitled():
    global untitled, original
    untitled = File.current()
    assert isinstance(untitled, File)
    assert untitled == File.current()
    assert untitled.path is None and untitled.title and not untitled.modified
    (original,) = untitled.models
    assert isinstance(original, Model)
    assert original == untitled.main_model == untitled.active_model
    assert original.current_step == 1
    with check.assertRaises(AttributeError):
        untitled.path = "other.ldr"
    with check.assertRaises(AttributeError):
        original.name = "renamed.ldr"

    rejected = []

    def worker():
        getters = (
            File.current,
            lambda: untitled.models,
            lambda: original.name,
        )
        for getter in getters:
            try:
                getter()
            except RuntimeError:
                rejected.append(True)

    thread = Thread(target=worker)
    thread.start()
    thread.join()
    assert len(rejected) == 3


def check_mpd():
    global document, snapshot, main, child, removed
    with check.assertRaises(InvalidHandleError):
        _ = untitled.title
    with check.assertRaises(InvalidHandleError):
        _ = original.name
    document = File.current()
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


def check_selection():
    assert File.current() == document
    assert document.models == snapshot
    assert document.active_model == child != document.main_model
    assert document.active_model in document.models
    assert document.modified


def check_model_list():
    assert len(snapshot) == 3
    assert main.name == "Renamed.ldr"
    assert document.models == (child, main)
    assert document.main_model == child
    assert document.active_model in document.models
    with check.assertRaises(InvalidHandleError):
        _ = removed.name


def check_reload():
    assert File.current() == document
    assert document.models == (document.active_model,)
    assert document.main_model.name == "single.ldr"
    assert document.main_model not in snapshot
    for model in snapshot:
        with check.assertRaises(InvalidHandleError):
            _ = model.current_step


def check_replacement():
    assert File.current() != document
    assert File.current().path is None
    assert snapshot[0] == main != child
    with check.assertRaises(InvalidHandleError):
        _ = document.models
    for model in snapshot:
        with check.assertRaises(InvalidHandleError):
            _ = model.name
