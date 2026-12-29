"""Fixed stdio trial dispatcher. The host calls serve on the Qt application thread."""

import ast
import base64
from itertools import islice
import json
import os
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory

import leocad


workspace = Path.cwd()
document = leocad.File()
state = "new"


def fields(properties, *required):
    return dict(type="object", properties=properties, required=required, additionalProperties=False)


# describe() is loaded from the same bundled exporter as the Python reference.
api = dict(describe(leocad))
tools = []
operations = {}
references = {}
tokens = {}
reference_types = set()
collection_names = {"Selection"}
pagination = dict(offset=dict(type="integer", default=0, minimum=0),
                  limit=dict(type="integer", default=100, minimum=0, maximum=1000))


def reference(value, *, key=None):
    # Different wrappers for a live object share its private lifetime ID.
    # Collection keys use the owner's token and property name instead.
    if key is None:
        key = value.part_id if isinstance(value, leocad.PartInfo) else value._identity
    identity = (type(value), key)
    if identity in tokens:
        return tokens[identity]
    token = f"{type(value).__name__}:{os.urandom(12).hex()}"
    references[token] = (value, identity)
    tokens[identity] = token
    return token


def forget(token):
    _, identity = references.pop(token)
    del tokens[identity]


def live(value):
    try:
        if type(value).__name__ in collection_names:
            len(value)
        elif not isinstance(value, leocad.PartInfo):
            _ = value._identity
    except leocad.InvalidHandleError:
        return False
    return True


def resolve(token, expected):
    value, _ = references.get(token, (None, None))
    if not isinstance(value, expected):
        raise ValueError(f"Unknown or invalid {expected.__name__} reference")
    if not live(value):
        forget(token)
        raise ValueError(f"Expired {expected.__name__} reference")
    return value


def refresh_references():
    global model_ref
    # Native lifetimes identify exactly which descendants disappeared.
    for token, (value, _) in list(references.items()):
        if not live(value):
            forget(token)
    model_ref = reference(document.main_model)


model_ref = reference(document.main_model)


def ref_schema(name):
    reference_types.add(getattr(leocad, name))
    return {"type": "string", "pattern": f"^{name}:[0-9a-f]{{24}}$",
            "description": f"{name} reference.", "x-leocad-ref": name}


def annotation(node):
    """Translate the exporter's annotations without evaluating Python code."""
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.BitOr):
        left = annotation(node.left)
        choices = [*left.get("anyOf", [left]), annotation(node.right)]
        # A reference in str | Model must never fall back to a literal part ID.
        if any("x-leocad-ref" in choice for choice in choices):
            for choice in choices:
                if choice == {"type": "string"}:
                    choice["pattern"] = r"^(?![A-Za-z]+:)"
        return dict(anyOf=choices)
    if isinstance(node, ast.Subscript):
        container = ast.unparse(node.value)
        if container == "tuple":
            elements = [annotation(item) for item in node.slice.elts]
            array = dict(type="array", minItems=len(elements), maxItems=len(elements))
            if all(item == elements[0] for item in elements):
                array["items"] = elements[0]
            else:
                array["prefixItems"] = elements
            return array
        if container in ("Iterable", "list"):
            return dict(type="array", items=annotation(node.slice), maxItems=1000)
    name = ast.unparse(node)
    primitives = {"str": "string", "int": "integer", "float": "number", "bool": "boolean", "None": "null"}
    if name in primitives:
        return dict(type=primitives[name])
    if api.get(name, {}).get("kind") == "class":
        return ref_schema(name)
    if isinstance(node, ast.Attribute):
        owner = api[node.value.id]["members"][node.attr]
        if owner["kind"] == "enum":
            return {"type": "string", "enum": list(owner["values"].values()), "x-leocad-enum": name}
    raise ValueError(f"Unsupported MCP annotation: {name}")


def parameters(variant, adapter=None):
    args = ast.parse(f"def {variant['signature']}: pass").body[0].args
    defaults = [None] * (len(args.args) - len(args.defaults)) + args.defaults + args.kw_defaults
    properties = {}
    required = []
    for arg, default in zip(args.args + args.kwonlyargs, defaults):
        key = arg.arg
        if key == "self" or (adapter in ("png", "part_png") and key in ("path", "first_step", "last_step")):
            continue
        if adapter == "batch" and key == "pieces":
            placement, = api["PieceCollection"]["members"]["add"]["overloads"]
            schema = dict(type="array", items=parameters(placement), maxItems=1000)
        elif adapter in ("save", "open") and key == "path":
            schema = dict(type="string")
        else:
            schema = annotation(arg.annotation)
        if default is None:
            required.append(key)
        elif isinstance(default, ast.Attribute):
            owner, enum, member = ast.unparse(default).split(".")
            schema["default"] = api[owner]["members"][enum]["values"][member]
        else:
            schema["default"] = ast.literal_eval(default)
        if adapter in ("png", "part_png") and key in ("width", "height"):
            schema.update(minimum=1, maximum=2048, default=512)
        if key == "limit":
            schema.update(minimum=0, maximum=200)
        properties[key] = schema
    return fields(properties, *required)


def receiver_key(owner):
    if owner in (leocad, leocad.File):
        return None
    if owner.__name__.endswith("Collection"):
        return "collection"
    return re.sub(r"(?<!^)(?=[A-Z])", "_", owner.__name__).lower()


def setter_schema(member):
    value = ast.parse(member.get("setter_type", member["type"]), mode="eval").body
    return dict(annotation(value), description=member["doc"])


def expose(owner, name, adapter=None, *, setter=False):
    members = api if owner is leocad else api[owner.__name__]["members"]
    tool_name = name if owner is leocad or adapter == "batch" else f"{owner.__name__}_{name}"
    if adapter in ("new", "open"):
        empty, loaded = members["__init__"]["overloads"]
        variant = loaded if adapter == "open" else empty
        variants = [(parameters(variant, adapter), variant["doc"] + " Discard the current document on success.")]
    elif adapter == "properties":
        props = {key: item for key, item in members.items() if item["kind"] == "property"}
        if setter:
            writable = {key: setter_schema(item) for key, item in props.items() if not item["readonly"]}
            if not writable:
                return
            variants = [(fields(writable), "Set writable properties atomically and return their updated values.")]
        else:
            for item in props.values():
                if item["type"].endswith("Collection"):
                    collection_names.add(item["type"])
                    reference_types.add(getattr(leocad, item["type"].removesuffix("Collection")))
            descriptions = [f"{key} ({item['type']}) — {item['doc']}" for key, item in props.items()]
            names = dict(type="array", items=dict(type="string", enum=list(props)), maxItems=len(props),
                         description="\n".join(descriptions))
            variants = [(fields(dict(properties=names)), "Read named properties. Omit properties to read all.")]
    else:
        variants = [(parameters(v, adapter), v["doc"]) for v in members[name]["overloads"]]

    receiver = receiver_key(owner)
    for schema, doc in variants:
        if receiver:
            properties = schema["properties"]
            if receiver in properties:
                raise ValueError(f"Receiver conflicts with {tool_name} argument {receiver}")
            properties[receiver] = ref_schema(owner.__name__)
            if adapter == "properties" and not setter:
                plural = receiver + "s"
                properties[plural] = dict(type="array", items=properties[receiver], minItems=1, maxItems=1000)
                properties["collection"] = ref_schema(owner.__name__ + "Collection")
                properties.update(pagination)
                schema["dependentRequired"] = {key: ["collection"] for key in pagination}
                choices = [dict(required=[key]) for key in (receiver, plural, "collection")]
                schema["oneOf"] = choices.copy()
                if owner is leocad.Model:
                    schema["oneOf"].append({"not": dict(anyOf=choices)})
            elif owner is leocad.Model:
                properties[receiver]["description"] += " Defaults to File.main_model."
            elif setter:
                plural = receiver + "s"
                properties[plural] = dict(type="array", items=properties[receiver], minItems=1,
                                          maxItems=1000, uniqueItems=True)
                schema["oneOf"] = [dict(required=[key]) for key in (receiver, plural)]
            elif adapter == "part_png":
                properties["part_id"] = dict(type="string")
                schema["oneOf"] = [dict(required=[key]) for key in (receiver, "part_id")]
            else:
                schema["required"] += (receiver,)
        if adapter == "batch":
            properties["compact"] = dict(type="boolean", default=False,
                                         description="Return only model, added_count and total piece_count.")
        if len(variants) > 1:
            schema["description"] = doc
    schema = variants[0][0] if len(variants) == 1 else dict(type="object", anyOf=[s for s, _ in variants])
    doc = "\n\n".join(text for _, text in variants)
    if adapter == "properties" and not setter and receiver:
        doc += (f" Pass {receiver} for a single object or {receiver}s for an array in input order."
                " Pass collection with optional offset and limit for {count, items} in collection order."
                " Each list or collection item includes ref. Use properties=[] for references only.")
        if owner is leocad.Model:
            doc += " Defaults to File.main_model."
    elif adapter == "properties" and not setter:
        doc += " Return the current file's properties as a single object."
    if setter and owner is not leocad.Model:
        doc += f" Supply either {receiver} or {receiver}s from one model. Batch results include ref in input order."
    if adapter in ("png", "part_png"):
        doc = doc.split(". ")[0] + ". Return a single PNG. Dimensions default to 512 and accept 1 to 2048."
    elif adapter == "open":
        doc += " Use an existing .ldr or .mpd filename in the workspace."
    elif adapter == "save":
        doc += " Use a new .ldr or .mpd filename in the workspace."
    tools.append(dict(name=tool_name, description=doc, inputSchema=schema))
    operations[tool_name] = (owner, name, receiver, adapter, setter)


# Only explicitly selected operations on the background file and library.
for owner, names in (
    (leocad, ("search_parts", "get_part", "get_colors")),
    (leocad.ModelCollection, ("add", "duplicate", "remove")),
    (leocad.Model, ("get_parts_list", "set_selection")),
    (leocad.PieceCollection, ("remove", "clear")),
    (leocad.CameraCollection, ("add", "remove", "clear")),
    (leocad.LightCollection, ("add", "remove", "clear")),
    (leocad.Camera, ("set_viewpoint", "frame")),
):
    for name in names:
        expose(owner, name)

for owner in (leocad.Piece, leocad.Model, leocad.Camera, leocad.Light, leocad.File):
    expose(owner, "get_properties", "properties")
    expose(owner, "set_properties", "properties", setter=True)

expose(leocad.Model, "add_pieces", "batch")
expose(leocad.Model, "save_image", "png")
expose(leocad.PartInfo, "save_image", "part_png")
expose(leocad.File, "new", "new")
expose(leocad.File, "open", "open")
expose(leocad.File, "save", "overwrite")
expose(leocad.File, "save_as", "save")


tools.append(dict(
    name="Selection_get_objects",
    description="Return the total count and a page of compact object summaries in selection order.",
    inputSchema=fields(dict(selection=ref_schema("Selection"), **pagination), "selection"),
))


def snapshot(value):
    cls = type(value)
    data = {}
    if cls in reference_types:
        data["ref"] = reference(value)
        # Keep live handles small. Snapshot values retain their full property data.
        if cls is leocad.Piece:
            return dict(data, part_id=value.part_id, color=value.color)
        if hasattr(cls, "name"):
            return dict(data, name=value.name)
    data.update((key, getattr(value, key)) for key, prop in vars(cls).items() if isinstance(prop, property))
    return data


def workspace_file(path, *, existing=True):
    if (not path or any(c in path for c in "/\\:\0\r\n") or (os.name == "nt" and os.path.isreserved(path))
            or Path(path).suffix.lower() not in (".ldr", ".mpd")):
        raise ValueError("Use a single .ldr or .mpd filename in the workspace.")
    destination = workspace / path
    if existing and (destination.is_symlink() or not destination.is_file() or destination.resolve().parent != workspace):
        raise ValueError("Expected an existing regular file in the workspace.")
    return destination


def replace_document(path=None):
    global document
    candidate = leocad.File() if path is None else leocad.File(workspace_file(path))
    document.close()
    document = candidate
    refresh_references()
    return dict(path=path, main_model=document.main_model)


def save_current():
    if document.path is None:
        raise ValueError("Use File_save_as to name the untitled file.")
    path = Path(document.path)
    if workspace_file(path.name) != path:
        raise ValueError("The current file is outside the workspace.")
    return document.save()


def save_as(path):
    destination = workspace_file(path, existing=False)
    # Reserve the name exclusively, including against dangling symlinks.
    destination.touch(exist_ok=False)
    try:
        document.save_as(destination)
    except Exception:
        destination.unlink(missing_ok=True)
        raise
    return dict(path=path)


def render(save_image, width=512, height=512, **options):
    with TemporaryDirectory(dir=workspace) as directory:
        path = Path(directory) / "image.png"
        save_image(path, width=width or 512, height=height or 512, **options)
        data = base64.b64encode(path.read_bytes()).decode("ascii")
    return dict(type="image", mimeType="image/png", data=data)


def convert(value, schema, path):
    """Validate and convert before invoking a binding, including overload selection."""
    if "anyOf" in schema:
        errors = []
        for option in schema["anyOf"]:
            try:
                converted = convert(value, option, path)
                break
            except ValueError as exc:
                errors.append(str(exc))
        else:
            raise ValueError("; ".join(errors))
    elif "x-leocad-ref" in schema:
        if not isinstance(value, str):
            raise ValueError(f"{path} needs a {schema['x-leocad-ref']} reference")
        converted = resolve(value, getattr(leocad, schema["x-leocad-ref"]))
    elif "x-leocad-enum" in schema:
        owner, name = schema["x-leocad-enum"].split(".")
        if value not in schema["enum"]:
            raise ValueError(f"{path} must be one of {schema['enum']}")
        converted = getattr(getattr(leocad, owner), name)(value)
    elif schema["type"] == "object":
        if not isinstance(value, dict):
            raise ValueError(f"{path} must be an object")
        for key in schema["required"]:
            if key not in value:
                raise ValueError(f"Missing {path}.{key}")
        converted = {}
        for key, item in value.items():
            if key not in schema["properties"]:
                raise ValueError(f"Unknown {path}.{key}")
            converted[key] = convert(item, schema["properties"][key], f"{path}.{key}")
    elif schema["type"] == "array":
        if not isinstance(value, list) or not schema.get("minItems", 0) <= len(value) <= schema["maxItems"]:
            raise ValueError(f"Invalid array length for {path} (maximum {schema['maxItems']})")
        converted = []
        for index, item in enumerate(value):
            item_path = f"{path}[{index}]"
            if path == "arguments.pieces" and isinstance(item, dict) and "part_id" in item:
                item_path += f" (part_id={item['part_id']!r})"
            item_schema = schema["items"] if "items" in schema else schema["prefixItems"][index]
            converted.append(convert(item, item_schema, item_path))
    else:
        kind = schema["type"]
        types = dict(string=str, integer=int, boolean=bool, number=(int, float), null=type(None))
        if not isinstance(value, types[kind]) or (kind in ("number", "integer") and isinstance(value, bool)):
            raise ValueError(f"{path} must be {kind}")
        if "enum" in schema and value not in schema["enum"]:
            raise ValueError(f"Unknown property {value!r}")
        if "pattern" in schema and not re.match(schema["pattern"], value):
            raise ValueError(f"{path} must be a literal string")
        converted = value
    if "minimum" in schema and value is not None and value < schema["minimum"]:
        raise ValueError(f"{path} must be at least {schema['minimum']}")
    if "maximum" in schema and value is not None and value > schema["maximum"]:
        raise ValueError(f"{path} must be between {schema['minimum']} and {schema['maximum']}")
    return converted


def text_result(result):
    return dict(type="text", text=json.dumps(result, default=snapshot, allow_nan=False))


def property_value(target, name, owner_ref):
    value = getattr(target, name)
    if type(value).__name__ in collection_names:
        return dict(ref=reference(value, key=(owner_ref, name)), count=len(value))
    return value


def set_properties(targets, values):
    if not values:
        raise ValueError("Supply at least one writable property")
    target = targets[0]
    if len(targets) == 1 and len(values) == 1:
        name, value = next(iter(values.items()))
        setattr(target, name, value)
        return

    if isinstance(target, leocad.Model):
        # Navigation isn't undoable. Restore it on failure, and do the
        # non-undoable rename only after all other setters have succeeded.
        step = target.current_step
        with target.edit("Set model properties"):
            try:
                for name in sorted(values, key=lambda field: (field == "name", field)):
                    setattr(target, name, values[name])
            except Exception:
                target.current_step = step
                raise
        return

    if "transform" in values and values.keys() & {"position", "rotation", "rotation_matrix"}:
        raise ValueError("Choose a full transform or its components")
    if "rotation" in values and "rotation_matrix" in values:
        raise ValueError("Choose one rotation representation")
    if values.get("focused") and values.get("selected") is False:
        raise ValueError("A focused object must be selected")
    if len(targets) > 1 and values.get("focused"):
        raise ValueError("Only one object can be focused")

    model = target._model
    if any(obj._model != model for obj in targets[1:]):
        raise ValueError("All objects must belong to one model")
    with model.edit("Set object properties"):
        for obj in targets:
            set_object_properties(obj, values)


def set_object_properties(target, values):

    # Both native setters validate against the other endpoint. Move the
    # hide step first if the new show step would cross the old hide step.
    names = sorted(values)
    if "step_show" in values and "step_hide" in values:
        show, hide = values["step_show"], values["step_hide"]
        if hide is not None and show >= hide:
            raise ValueError("step_show must be earlier than step_hide")
        old_hide = target.step_hide
        last = "step_show" if old_hide is not None and show >= old_hide else "step_hide"
        names.remove(last)
        names.append(last)

    for name in names:
        setattr(target, name, values[name])


def collection_page(collection, offset=0, limit=100):
    count = len(collection)
    start = min(offset, count)
    stop = min(start + limit, count)
    items = list(islice(collection, start, stop)) if isinstance(collection, leocad.Selection) else collection[start:stop]
    return dict(count=count, items=items)


def read_many(targets, names):
    items = []
    for target in targets:
        ref = reference(target)
        items.append(dict(ref=ref, **{key: property_value(target, key, ref) for key in names}))
    return items


def call(entry, arguments):
    args = convert(arguments, entry["inputSchema"], "arguments")
    if entry["name"] == "Selection_get_objects":
        return text_result(collection_page(args.pop("selection"), **args))

    owner, name, receiver, adapter, setter = operations[entry["name"]]
    if setter and owner is not leocad.Model:
        plural = receiver + "s"
        if (receiver in args) == (plural in args):
            raise ValueError(f"Provide either {receiver} or {plural}")
        if plural in args:
            targets = args.pop(plural)
            refs = arguments[plural]
            if len(set(refs)) != len(refs):
                raise ValueError("Duplicate object reference")
            set_properties(targets, args)
            return text_result(read_many(targets, args))
    if adapter == "part_png":
        if ("part_id" in args) == (receiver in args):
            raise ValueError("Provide either part_id or part_info")
        if "part_id" in args:
            args[receiver] = leocad.get_part(args.pop("part_id"))
    if adapter == "properties" and not setter:
        choices = entry["inputSchema"]["properties"]["properties"]["items"]["enum"]
        names = args.pop("properties", choices)
        if receiver:
            plural = receiver + "s"
            supplied = sum(key in args for key in (receiver, plural, "collection"))
            if supplied > 1 or (not supplied and owner is not leocad.Model):
                raise ValueError(f"Provide one of {receiver}, {plural} or collection")
            if "collection" in args:
                page = collection_page(**args)
                page["items"] = read_many(page["items"], names)
                return text_result(page)
            if pagination.keys() & args.keys():
                raise ValueError("offset and limit require a collection")
            if plural in args:
                return text_result(read_many(args[plural], names))
    target = document if owner is leocad.File else owner
    if receiver:
        target = args.pop(receiver) if receiver in args else document.main_model
    owner_ref = arguments.get(receiver, model_ref) if receiver else None
    if adapter == "properties":
        if setter:
            set_properties([target], args)
            names = args.keys()
        return text_result({key: property_value(target, key, owner_ref) for key in names})
    if adapter in ("png", "part_png"):
        return render(target.save_image, **args)
    if adapter in ("new", "open"):
        result = replace_document(**args)
    elif adapter == "overwrite":
        result = save_current()
    elif adapter == "save":
        result = save_as(**args)
    else:
        compact = adapter == "batch" and args.pop("compact", False)
        result = getattr(target, name)(**args)
        if name == "clear" or (name == "remove" and owner is leocad.ModelCollection):
            refresh_references()
        elif name == "remove":
            for key in args:
                forget(arguments[key])
        if adapter == "batch":
            summary = dict(model=arguments.get(receiver, model_ref), piece_count=len(target.pieces))
            if compact:
                summary["added_count"] = len(result)
            else:
                summary.update(pieces=result, parts_list=target.get_parts_list())
            result = summary
    return text_result(result)


def error(code, message):
    return dict(error=dict(code=code, message=message))


def dispatch(method, params):
    global state
    if method == "ping":
        return dict(result={})
    if method == "initialize":
        if state != "new" or not isinstance(params.get("protocolVersion"), str):
            return error(-32602, "Expected a single initialization with protocolVersion")
        state = "initializing"
        return dict(result=dict(protocolVersion="2025-11-25", capabilities=dict(tools={}),
                                serverInfo=dict(name="leocad", version=leocad.__version__)))
    if state != "ready":
        return error(-32002, "Send initialize and notifications/initialized first")
    if method == "tools/list":
        return dict(result=dict(tools=tools))
    if method != "tools/call":
        return error(-32601, "Unknown method")
    entry = next((item for item in tools if item["name"] == params.get("name")), None)
    if entry is None:
        return error(-32602, "Unknown tool")
    args = params.get("arguments", {})
    try:
        return dict(result=dict(content=[call(entry, args)]))
    except Exception as exc:
        return dict(result=dict(isError=True, content=[dict(type="text", text=f"{entry['name']}: {exc}")]))


def reject_constant(value):
    raise ValueError(value)


def serve(line):
    global state
    # The runtime restores the streams after every invocation. Keep incidental
    # Python prints out of the single response captured by the host.
    output = sys.stdout
    sys.stdout = sys.stderr
    request_id = None
    try:
        request = json.loads(line, parse_constant=reject_constant)
    except (ValueError, RecursionError):
        reply = error(-32700, "Parse error")
    else:
        if (not isinstance(request, dict) or request.get("jsonrpc") != "2.0"
                or not isinstance(request.get("method"), str)
                or ("id" in request and type(request["id"]) not in (int, str))):
            reply = error(-32600, "Invalid request")
        elif "id" not in request:
            if request["method"] == "notifications/initialized" and state == "initializing":
                state = "ready"
            return
        else:
            request_id = request["id"]
            params = request.get("params", {})
            reply = dispatch(request["method"], params) if isinstance(params, dict) else error(-32602, "Expected object params")
    output.write(json.dumps(dict(jsonrpc="2.0", id=request_id, **reply), allow_nan=False))
