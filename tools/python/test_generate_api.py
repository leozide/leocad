"""Exercise generation with the real embedded module and disposable outputs."""

import ast
from contextlib import redirect_stderr
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import generate_api


@unittest.skipUnless(os.environ.get("LEOCAD_BINDINGS_TEST"), "set LEOCAD_BINDINGS_TEST")
class GenerateApiTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "new tree"
        self.stub = self.root / "docs/python/leocad.pyi"
        self.reference = self.root / "docs/python-api.md"
        self.binary = Path(os.environ["LEOCAD_BINDINGS_TEST"]).resolve()
        self.command = [sys.executable, generate_api.__file__, "--bindings", str(self.binary),
                        "--output-root", str(self.root)]

    def run_tool(self, *args, expected=0):
        result = subprocess.run(self.command + list(args), capture_output=True, text=True)
        self.assertEqual(result.returncode, expected, result.stderr)
        return result.stderr

    def snapshot(self):
        return {path: (path.read_bytes(), path.stat().st_mtime_ns)
                for path in self.root.rglob("*") if path.is_file()}

    def test_repeat_and_check(self):
        errors = self.run_tool("--check", expected=1)
        self.assertFalse(self.root.exists())
        for path in (self.stub, self.reference):
            self.assertIn(path.name, errors)
        self.run_tool()
        first = self.snapshot()
        self.assertEqual(set(first), {self.stub, self.reference})
        self.run_tool()
        for path, (data, _) in first.items():
            self.assertEqual(data, path.read_bytes())

        current = self.snapshot()
        self.run_tool("--check")
        self.assertEqual(current, self.snapshot())
        self.stub.write_bytes(b"stale")
        self.reference.unlink()
        stale = self.snapshot()
        errors = self.run_tool("--check", expected=1)
        for path in (self.stub, self.reference):
            self.assertIn(path.name, errors)
        self.assertEqual(stale, self.snapshot())

    def test_missing_documentation(self):
        api = generate_api.export(self.binary)
        api["members"]["File"]["members"]["undocumented"] = dict(
            kind="property", doc="", type="int", readonly=True,
        )
        errors = io.StringIO()
        with mock.patch.object(generate_api, "export", return_value=api), \
                mock.patch.object(sys, "argv", self.command[1:] + ["--check"]), \
                redirect_stderr(errors):
            self.assertEqual(generate_api.main(), 1)
        self.assertIn("Undocumented public member leocad.File.undocumented", errors.getvalue())
        self.assertFalse(self.root.exists())

    def test_public_members_and_types(self):
        self.run_tool()
        api = generate_api.export(self.binary)
        stub = self.stub.read_text(encoding="utf-8")
        reference = self.reference.read_text(encoding="utf-8")
        for collection in ("Model", "Piece", "Camera", "Light"):
            self.assertIn(f"Mutable collection (cannot be reassigned) · `{collection}Collection`", reference)
        module = ast.parse(stub)
        self.assertTrue(ast.get_docstring(module))
        entries = {node.name: node for node in module.body
                   if isinstance(node, (ast.FunctionDef, ast.ClassDef))}
        constants = {node.target.id for node in module.body if isinstance(node, ast.AnnAssign)}
        self.assertEqual(set(entries) | constants, set(api["members"]))
        writable_properties = {
            "Camera.far_plane", "Camera.focused", "Camera.fov_degrees", "Camera.name",
            "Camera.near_plane", "Camera.position", "Camera.projection", "Camera.selected",
            "Camera.target", "Camera.up",
            "Light.area_shape", "Light.area_size_x", "Light.area_size_y", "Light.blender_angle",
            "Light.blender_power", "Light.blender_radius", "Light.cast_shadow", "Light.color",
            "Light.focused", "Light.name", "Light.position", "Light.povray_area_grid_x",
            "Light.povray_area_grid_y", "Light.povray_fade_distance", "Light.povray_fade_power",
            "Light.povray_power", "Light.povray_spot_tightness", "Light.rotation",
            "Light.rotation_matrix", "Light.selected", "Light.spot_cone_angle",
            "Light.spot_penumbra_angle", "Light.transform", "Light.type",
            "Model.current_step", "Model.name", "Model.selection",
            "Piece.color", "Piece.focused", "Piece.part_id", "Piece.position", "Piece.rotation",
            "Piece.rotation_matrix", "Piece.selected", "Piece.step_hide", "Piece.step_show",
            "Piece.transform",
        }
        setters = set()
        for name, member in api["members"].items():
            if name in constants:
                self.assertIn(member["doc"], reference.replace("`", ""))
                self.assertIn(member["doc"], stub)
                continue
            node = entries[name]
            self.assertTrue(ast.get_docstring(node), name)
            self.assertIn(name, reference)
            if not isinstance(node, ast.ClassDef):
                continue
            methods = [item for item in node.body if isinstance(item, ast.FunctionDef)
                       and item.name != "__new__"]
            enums = [item for item in node.body if isinstance(item, ast.ClassDef)]
            self.assertEqual({item.name for item in methods + enums}, set(member["members"]))
            for enum in enums:
                label = f"{name}.{enum.name}"
                exported = member["members"][enum.name]
                self.assertEqual(exported["kind"], "enum")
                self.assertEqual(ast.unparse(enum.bases[0]), "StrEnum")
                self.assertEqual(ast.get_docstring(enum), exported["doc"])
                values = {item.targets[0].id: ast.literal_eval(item.value)
                          for item in enum.body if isinstance(item, ast.Assign)}
                self.assertEqual(values, exported["values"])
                for key, value in values.items():
                    self.assertIn(f'`{label}.{key}` = `"{value}"`', reference)
            for method in methods:
                label = f"{name}.{method.name}"
                self.assertIn(f"`{label}`", reference)
                self.assertTrue(ast.get_docstring(method), label)
                if member["members"][method.name]["kind"] == "property":
                    writable = label in writable_properties
                    self.assertEqual(member["members"][method.name]["readonly"], not writable)
                    decorators = [ast.unparse(d) for d in method.decorator_list]
                    if decorators == ["property"]:
                        continue
                    setters.add(label)
                    self.assertEqual(decorators, [method.name + ".setter"])
                    expected = member["members"][method.name].get(
                        "setter_type", member["members"][method.name]["type"]
                    )
                    for alias, expanded in generate_api.ALIASES.items():
                        expected = expected.replace(expanded, alias)
                    self.assertEqual(ast.unparse(method.args.args[1].annotation), expected)
                    self.assertEqual(ast.unparse(method.returns), "None")

        self.assertEqual(setters, writable_properties)
        self.assertEqual(reference.count("Read/write ·"), len(writable_properties))
        self.assertIn("def edit(\n        self,\n        label: str,\n        *,\n        add_keys: bool | None = None,\n    ) -> AbstractContextManager[None]:", stub)

        for text in (
            "class DocumentError(Error):", "@final\nclass File:",
            "def __new__(cls, _native: Never, /) -> Self:",
            "def open_file(path: str | PathLike[str]) -> File | None:",
            "def __init__(self, path: str | PathLike[str]) -> None:",
            "def __enter__(self) -> Self:", "def exit() -> Never:",
            "def models(self) -> ModelCollection:",
            "def __getitem__(self, index: str) -> Model:",
            "def add(self, name: str) -> Model:",
            "def duplicate(self, model: Model, name: str) -> Model:",
            "def cameras(self) -> CameraCollection:",
            "def lights(self) -> LightCollection:",
            "def pieces(self) -> PieceCollection:",
            "def add_pieces(self, pieces: Iterable[dict[str, object]]) -> tuple[Piece, ...]:",
            "def get_parts_list(self) -> list[tuple[str, int, int]]:",
            "def __getitem__(self, index: int) -> Piece:",
            "def __getitem__(self, index: slice) -> tuple[Light, ...]:",
            "def __iter__(self) -> Iterator[Camera]:",
            "part_id: str | Model,",
            "rotation: _Vector3 = (0, 0, 0),",
            "projection: Camera.Projection = Camera.Projection.PERSPECTIVE,",
            "type: Light.Type,",
            "def get_add_keys() -> bool:",
            "def set_add_keys(enabled: bool) -> None:",
            "def selection(self, value: Iterable[Piece | Camera | Light]) -> None:",
            "def set_selection(\n        self,\n        objects: Iterable[Piece | Camera | Light],\n        *,\n        focus: Piece | Camera | Light | None = None,\n    ) -> None:",
            "def __iter__(self) -> Iterator[Piece | Camera | Light]:",
            "def __contains__(self, object: Piece | Camera | Light) -> bool:",
            "def main_model(self) -> Model | None:",
            "def transform(self) -> _Matrix4:",
            "_Matrix4 = tuple[_Vector4, _Vector4, _Vector4, _Vector4]",
            "def type(self) -> Light.Type:",
            "def type(self, value: Light.Type) -> None:",
            "def area_shape(self, value: Light.AreaShape) -> None:",
            "def projection(self) -> Camera.Projection:",
            "def projection(self, value: Camera.Projection) -> None:",
        ):
            self.assertIn(text, stub)
        self.assertEqual(stub.count("@overload"), 14)
        exit_method = next(m for m in entries["File"].body
                           if isinstance(m, ast.FunctionDef) and m.name == "__exit__")
        self.assertEqual(len(exit_method.args.posonlyargs), 4)
        for text in ("Create an untitled background file", "Return False on cancellation",
                     "Multiply (x, y, z, 1) on the left", "propagate exceptions"):
            self.assertIn(text, " ".join(stub.split()))
            self.assertIn(text, reference)


if __name__ == "__main__":
    unittest.main()
