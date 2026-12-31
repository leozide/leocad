"""Export the built-in API without reading live properties."""

from enum import StrEnum
import json
import re
import types

import leocad


def signature(owner, name, text):
    """Refine type information erased by the native calling convention."""
    text = text.replace("leocad.", "")
    text = re.sub(r"\bself: \w+", "self", text)
    text = text.replace("path: object", "path: str | PathLike[str]")
    if owner.__name__.endswith("Collection"):
        item = owner.__name__.removesuffix("Collection")
        if name == "__iter__":
            return text.replace("-> object", f"-> Iterator[{item}]")
        if name == "__contains__":
            return text
        if name == "add":
            vector = "tuple[float, float, float]"
            types = {
                "part_id": "str | Model", "position": vector, "rotation": vector,
                "step_show": "int | None", "step_hide": "int | None",
                "target": vector, "up": vector, "name": "str | None",
                "color": "int" if item == "Piece" else vector,
                "projection": "Camera.Projection", "fov_degrees": "float",
                "type": "Light.Type",
            }
            return re.sub(r"\b(\w+): object", lambda m: f"{m[1]}: {types[m[1]]}", text)
    if name == "__exit__":
        text = text.replace("exc_type: object", "exc_type: type[BaseException] | None")
        text = text.replace("exc_value: object", "exc_value: BaseException | None")
        text = text.replace("traceback: object", "traceback: TracebackType | None")
    elif name == "__enter__":
        text = text.replace("-> File", "-> Self")
    elif name == "__eq__":
        # Python's comparison protocol accepts unrelated objects via NotImplemented.
        text = re.sub(r"arg0: \w+", "other: object, /", text)
    elif name == "edit":
        text = text.replace("label: object", "label: str")
        text = text.replace("add_keys: object = None", "add_keys: bool | None = None")
        text = text.replace("-> _Edit", "-> AbstractContextManager[None]")
    elif name == "add_pieces":
        text = text.replace("pieces: object", "pieces: Iterable[dict[str, object]]")
    elif name == "search_parts":
        text = text.replace("limit: object", "limit: int").replace("offset: object", "offset: int")
    elif name == "get_part":
        text = text.replace("part_id: object", "part_id: str")
    elif name == "set_viewpoint":
        text = text.replace("viewpoint: str", "viewpoint: Camera.Viewpoint")
        text = re.sub(r"(position|target|up): object", r"\1: tuple[float, float, float]", text)
    elif name in {"save_image", "frame"}:
        text = re.sub(r"(width|height|step|first_step|last_step): object", r"\1: int | None", text)
        text = text.replace("transparent: object", "transparent: bool")
        text = text.replace("viewpoint: object", "viewpoint: Camera.Viewpoint | None")
        text = re.sub(r"(latitude|longitude): object", r"\1: float | None", text)
        if owner is leocad.PartInfo:
            text = text.replace("orientation: object", "orientation: tuple[float, float, float]")
            text = text.replace("color: object", "color: int")
    elif name == "set_add_keys":
        text = text.replace("enabled: object", "enabled: bool")
    elif name == "set_selection":
        text = text.replace("objects: object", "objects: Iterable[Piece | Camera | Light]")
        text = text.replace("focus: object = None", "focus: Piece | Camera | Light | None = None")
    elif name in {"add", "discard", "__contains__"}:
        text = text.replace("object: object", "object: Piece | Camera | Light")
    elif name == "__iter__":
        text = text.replace("-> object", "-> Iterator[Piece | Camera | Light]")
    elif name == "__len__":
        text = text.replace("-> object", "-> int")
    elif name == "exit":
        text = text.replace("-> None", "-> Never")
    return text


def overloads(owner, name, doc):
    """pybind11 includes the signature and per-overload help in __doc__."""
    blocks = re.split(rf"(?m)^\d+\. (?={name}\()", doc or "")
    if len(blocks) > 1:
        blocks.pop(0)
    for block in blocks:
        header, _, description = block.strip().partition("\n")
        if not header.startswith(name + "(") or ") -> " not in header:
            raise ValueError(f"Missing signature for {name}")
        yield dict(signature=signature(owner, name, header), doc=description.strip())


def describe(owner):
    for name, member in vars(owner).items():
        if name.startswith("_") and name not in {
            "__version__", "__init__", "__enter__", "__exit__", "__eq__",
            "__iter__", "__len__", "__contains__", "__getitem__"
        }:
            continue
        if name == "__init__" and isinstance(member, types.WrapperDescriptorType):
            # Native-only handles have the default CPython tp_init wrapper.
            continue
        if isinstance(member, type):
            if issubclass(member, StrEnum):
                yield name, dict(kind="enum", doc=member.__doc__,
                                 values={item.name: item.value for item in member})
            elif issubclass(member, Exception):
                yield name, dict(kind="exception", doc=member.__doc__,
                                 base=member.__base__.__name__, members=dict(describe(member)))
            else:
                # CPython's Py_TPFLAGS_BASETYPE is clear on pybind11 final classes.
                yield name, dict(kind="class", doc=member.__doc__,
                                 final=not member.__flags__ & (1 << 10),
                                 members=dict(describe(member)))
        elif isinstance(member, property):
            _, _, annotation = member.fget.__doc__.partition(" -> ")
            annotation = annotation.strip().replace("leocad.", "")
            if owner is leocad.Light and name == "type":
                annotation = "Light.Type"
            elif owner is leocad.Light and name == "area_shape":
                annotation = "Light.AreaShape"
            elif owner is leocad.Camera and name == "projection":
                annotation = "Camera.Projection"
            elif owner is leocad.Piece and name == "submodel":
                annotation = "Model | None"
            elif owner is leocad.Model and name == "bounds":
                annotation = "Bounds | None"
            elif owner is leocad.Model and name == "selection":
                annotation = "Selection"
            elif owner is leocad.Model and name == "focus":
                annotation = "Piece | Camera | Light | None"
            exported = dict(kind="property", doc=member.__doc__,
                            type=annotation, readonly=member.fset is None)
            if owner is leocad.Model and name == "selection":
                exported["setter_type"] = "Iterable[Piece | Camera | Light]"
            yield name, exported
        elif callable(member):
            yield name, dict(kind="function", overloads=list(overloads(owner, name, member.__doc__)))
        else:
            doc = next((line for line in owner.__doc__.splitlines()
                        if line.startswith(name + " ")), "")
            yield name, dict(kind="constant", type=type(member).__name__, doc=doc)


if __name__ == "__main__":
    # The module help ends with one descriptive line for each constant.
    overview = leocad.__doc__.rsplit("\n\n", 1)[0]
    print(json.dumps(dict(doc=overview, members=dict(describe(leocad)))))
