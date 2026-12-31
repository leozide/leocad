"""Run with python3 tests/python_mcp.py /path/to/leocad /path/to/library.bin."""

import base64
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory, TemporaryFile
from threading import Timer


def check(process, workspace):
    def send(method, params=None, request_id=1):
        message = dict(jsonrpc="2.0", method=method, params=params or {})
        if request_id is not None:
            message["id"] = request_id
        process.stdin.write(json.dumps(message, ensure_ascii=False).encode() + b"\n")
        process.stdin.flush()
        if request_id is not None:
            line = process.stdout.readline()
            assert line.endswith(b"\n"), line[:200]
            response = json.loads(line.decode())
            assert response["jsonrpc"] == "2.0" and response["id"] == request_id, response
            return response

    def call(tool_name, fail=False, **arguments):
        result = send("tools/call", dict(name=tool_name, arguments=arguments))["result"]
        assert result.get("isError", False) == fail, str(result)[:300]
        content, = result["content"]
        if fail:
            assert content["text"]
            return content["text"]
        elif content["type"] == "image":
            assert content["mimeType"] == "image/png"
            png = base64.b64decode(content["data"], validate=True)
            assert png.startswith(b"\x89PNG\r\n\x1a\n")
            assert struct.unpack(">II", png[16:24]) == (96, 64)
            return png
        else:
            return json.loads(content["text"])

    def model_collection(name, **args):
        return call("Model_get_properties", properties=[name], **args)[name]

    for line in (b"{", b"\xff", b"x" * (1024 * 1024 + 50)):
        process.stdin.write(line + b"\n")
        process.stdin.flush()
        assert json.loads(process.stdout.readline())["error"]["code"] == -32700
    init = send("initialize", dict(protocolVersion="2025-11-25", capabilities={},
                                  clientInfo=dict(name="test", version="1")), 0)["result"]
    assert init["protocolVersion"] == "2025-11-25" and "tools" in init["capabilities"]
    assert "Z=24 and 48" in init["instructions"] and str(workspace.resolve()) in init["instructions"]
    assert "error" in send("tools/list")
    send("notifications/initialized", request_id=None)
    assert send("ping", request_id="試験")["result"] == {}
    tools = send("tools/list")["result"]["tools"]
    owners = ("File", "Model", "Piece", "Camera", "Light")
    property_tools = {f"{owner}_get_properties" for owner in owners}
    property_tools.update(f"{owner}_set_properties" for owner in owners if owner != "File")
    assert {t["name"] for t in tools} == property_tools | {
        "search_parts", "get_part", "get_colors", "PartInfo_save_image", "add_pieces", "Model_save_image",
        "File_new", "File_open", "File_save", "File_save_as", "Model_get_parts_list",
        "ModelCollection_duplicate", "ModelCollection_remove", "CameraCollection_remove", "LightCollection_remove",
        "PieceCollection_clear", "CameraCollection_clear", "LightCollection_clear",
        "PieceCollection_remove", "ModelCollection_add", "CameraCollection_add",
        "Camera_set_viewpoint", "Camera_frame", "Model_set_selection",
        "Selection_get_objects", "LightCollection_add",
    }
    metadata = {tool["name"]: tool for tool in tools}
    writable = metadata["Model_set_properties"]["inputSchema"]["properties"]
    assert "last_step" not in writable and writable["selection"]["type"] == "array"
    assert "submodel" not in metadata["Piece_set_properties"]["inputSchema"]["properties"]
    for cls in ("Piece", "Camera", "Light"):
        props = metadata[f"{cls}_set_properties"]["inputSchema"]["properties"]
        key = cls.lower()
        shared, individual = props[key + "s"]["anyOf"]
        assert shared["items"] == props[key]
        assert individual["items"]["required"] == [key]
        assert individual["items"]["properties"] == {k: v for k, v in props.items() if k != key + "s"}
    for tool in ("PartInfo_save_image", "Model_save_image"):
        overwrite = metadata[tool]["inputSchema"]["properties"]["overwrite"]
        assert overwrite["type"] == "boolean" and overwrite["default"] is False
    assert metadata["Light_set_properties"]["inputSchema"]["properties"]["type"]["enum"] == [
        "point", "spot", "directional", "area"]
    paging = metadata["Selection_get_objects"]["inputSchema"]
    assert paging["required"] == ["selection"]
    assert paging["properties"]["selection"]["x-leocad-ref"] == "Selection"
    for cls in ("Piece", "Camera", "Light", "Model"):
        getter = metadata[f"{cls}_get_properties"]
        for phrase in ("single object", "array in input order", "{count, items}", "includes ref"):
            assert phrase in getter["description"]
        schema = getter["inputSchema"]
        fields = schema["properties"]
        assert fields[cls.lower() + "s"]["items"]["x-leocad-ref"] == cls
        assert fields["collection"]["x-leocad-ref"] == cls + "Collection"
        assert schema["dependentRequired"] == {"limit": ["collection"], "offset": ["collection"]}
    assert set(metadata["File_get_properties"]["inputSchema"]["properties"]) == {"properties"}
    assert "single object" in metadata["File_get_properties"]["description"]
    assert paging["properties"]["offset"]["default"] == 0
    assert paging["properties"]["limit"]["default"] == 100
    batch = metadata["add_pieces"]
    assert batch["inputSchema"]["required"] == ["pieces"]
    compact = batch["inputSchema"]["properties"]["compact"]
    assert compact["type"] == "boolean" and compact["default"] is False
    placement = batch["inputSchema"]["properties"]["pieces"]["items"]
    assert "Z=24, 48, 56, 80" in batch["description"] and "80 apart along X" in batch["description"]
    assert all(field["description"] for field in placement["properties"].values())
    assert "support Z + 24" in placement["properties"]["position"]["description"]
    assert "studs interlock" in metadata["get_part"]["inputSchema"]["properties"]["properties"]["description"]
    assert placement["required"] == ["part_id"]
    assert placement["properties"]["color"]["default"] == 16
    assert placement["properties"]["rotation"]["default"] == [0, 0, 0]
    assert "step_show" in placement["properties"] and "step_hide" in placement["properties"]
    assert [item["type"] for item in placement["properties"]["step_show"]["anyOf"]] == ["integer", "null"]
    assert placement["properties"]["part_id"]["anyOf"][1]["pattern"].startswith("^Model:")
    camera_schema = metadata["CameraCollection_add"]["inputSchema"]
    assert camera_schema["required"] == ["position", "target", "collection"]
    projection = camera_schema["properties"]["projection"]
    assert projection["enum"] == ["perspective", "orthographic"] and projection["default"] == "perspective"
    views = metadata["Camera_set_viewpoint"]["inputSchema"]["anyOf"]
    assert [v["required"] for v in views] == [["viewpoint", "camera"], ["position", "camera"],
                                             ["position", "target", "up", "camera"]]
    assert "front" in views[0]["properties"]["viewpoint"]["enum"]
    matrix = metadata["Piece_set_properties"]["inputSchema"]["properties"]["transform"]
    for dimension in (matrix, matrix["items"]):
        assert dimension["minItems"] == dimension["maxItems"] == 4
    assert matrix["items"]["items"]["type"] == "number"
    focus = metadata["Model_set_selection"]["inputSchema"]["properties"]["focus"]
    assert [branch.get("x-leocad-ref") for branch in focus["anyOf"]] == ["Piece", "Camera", "Light", None]
    assert focus["anyOf"][-1]["type"] == "null"
    if binary := os.getenv("LEOCAD_BINDINGS_TEST"):
        api = json.loads(subprocess.check_output([binary, "--export-api"],
                                                env={**os.environ, "QT_QPA_PLATFORM": "offscreen"}))["members"]
        for owner in owners:
            props = {k: v for k, v in api[owner]["members"].items() if v["kind"] == "property"}
            names = metadata[f"{owner}_get_properties"]["inputSchema"]["properties"]["properties"]
            assert set(names["items"]["enum"]) == set(props)
            setters = metadata.get(f"{owner}_set_properties", {}).get("inputSchema", {}).get("properties", {})
            for key, prop in props.items():
                assert prop["doc"] in names["description"] and prop["type"] in names["description"]
                assert (key in setters) == (not prop["readonly"])
                if key in setters:
                    assert setters[key]["description"] == prop["doc"]
        model_api = api["Model"]["members"]
        assert batch["description"] == model_api["add_pieces"]["overloads"][0]["doc"]
        assert placement["properties"]["position"]["description"] == api["Piece"]["members"]["position"]["doc"]
        assert metadata["search_parts"]["description"] == api["search_parts"]["overloads"][0]["doc"]
        file_api = api["File"]["members"]
        for name, variant in zip(("File_new", "File_open"), file_api["__init__"]["overloads"]):
            assert variant["doc"] in metadata[name]["description"]
        assert metadata["File_save"]["description"] == file_api["save"]["overloads"][0]["doc"]
        for variant in api["Camera"]["members"]["set_viewpoint"]["overloads"]:
            assert variant["doc"] in metadata["Camera_set_viewpoint"]["description"]
    for forbidden in ("get_collection", "eval", "open_file", "exit", "File_close", "Model_edit", "Piece_set_part_id"):
        assert send("tools/call", dict(name=forbidden))["error"]["code"] == -32602
    assert send("unknown")["error"]["code"] == -32601
    assert call("search_parts", query="3001.dat", limit=1)[0]["part_id"] == "3001.dat"
    assert call("search_parts", query="brick 2x4", limit=1)[0]["part_id"] == "3001.dat"
    part = call("get_part", part_id="3001.dat")
    assert part["bounds"]["min"] == [-40, -20, -24] and "connections" in part
    assert call("get_part", part_id="3001.DAT")["ref"] == part["ref"]
    assert call("get_part", part_id="3001.dat", properties=[]) == dict(ref=part["ref"])
    ids = ["3001.dat", "3020.dat", "3001.dat"]
    parts = call("get_part", part_ids=ids, properties=["part_id", "bounds"])
    assert [item["part_id"] for item in parts] == ids
    assert parts[0] == parts[2] == {key: part[key] for key in ("ref", "part_id", "bounds")}
    for invalid in ({}, dict(part_ids=[]), dict(part_ids=ids, part_id=ids[0]), dict(part_ids=ids * 34),
                    dict(part_ids=["3001.dat", "missing-test.dat"]), dict(part_id=ids[0], properties=["bad"])):
        call("get_part", fail=True, **invalid)
    assert any(c["code"] == 4 for c in call("get_colors"))
    call("PartInfo_save_image", part_id="3001.dat", color=4, orientation=[0, 0, 90], width=96, height=64)
    preview = call("PartInfo_save_image", part_info=part["ref"], width=96, height=64, path="part.png")
    assert (workspace / "part.png").read_bytes() == preview
    part_output = dict(part_info=part["ref"], width=96, height=64, path="part.png", color=4)
    call("PartInfo_save_image", fail=True, **part_output)
    assert (workspace / "part.png").read_bytes() == preview
    replaced = call("PartInfo_save_image", overwrite=True, **part_output)
    assert replaced != preview and (workspace / "part.png").read_bytes() == replaced
    model = call("File_get_properties", properties=["main_model"])["main_model"]["ref"]
    assert call("File_get_properties", properties=["main_model"])["main_model"]["ref"] == model
    file_props = call("File_get_properties")
    assert file_props["main_model"]["ref"] == model
    models = file_props["models"]["ref"]
    assert call("File_get_properties", properties=["models"])["models"] == dict(ref=models, count=1)
    assert file_props["path"] is None
    call("File_get_properties", fail=True, properties=["__class__"])
    call("Model_set_properties", fail=True, last_step=3)
    call("Model_set_properties", fail=True, model=model)
    assert call("Model_get_properties", properties=["bounds", "current_step"]) == dict(bounds=None, current_step=1)
    pieces_ref = model_collection("pieces", model=model)["ref"]
    assert model_collection("pieces") == dict(ref=pieces_ref, count=0)
    assert call("Piece_get_properties", collection=pieces_ref) == dict(count=0, items=[])
    for invalid in (dict(collection=model), dict(collection="unknown"), dict(collection=pieces_ref, offset=-1),
                    dict(collection=pieces_ref, limit=-1), dict(collection=pieces_ref, limit=1001),
                    dict(collection=pieces_ref, offset=True)):
        call("Piece_get_properties", fail=True, **invalid)
    first = call("add_pieces", pieces=[dict(part_id="3002.dat")])
    assert first["piece_count"] == 1 and first["model"] == model
    removed = first["pieces"][0]["ref"]
    pieces = [dict(part_id="3001.dat", color=4), dict(part_id="3020.dat", color=14, position=[0, 0, 8])]
    second = call("add_pieces", model=model, pieces=pieces)
    assert second["piece_count"] == 3 and len(second["pieces"]) == 2
    handle = second["pieces"][1]["ref"]
    for invalid in ({}, dict(pieces=[]), dict(pieces=[handle, model]), dict(piece=handle, pieces=[handle]),
                    dict(piece=handle, collection=pieces_ref), dict(pieces=[handle], collection=pieces_ref),
                    dict(piece=handle, offset=0), dict(pieces=[handle], limit=1), dict(pieces=[handle], properties=["bad"])):
        call("Piece_get_properties", fail=True, **invalid)
    call("Model_get_properties", fail=True, offset=0)
    call("Model_get_properties", fail=True, collection=pieces_ref)
    call("Model_get_properties", fail=True, model=model, models=[model])
    assert call("Piece_get_properties", piece=handle, properties=[]) == {}
    all_fields = call("Piece_get_properties", piece=handle)
    assert call("Piece_get_properties", pieces=[handle]) == [dict(ref=handle, **all_fields)]
    assert call("Piece_get_properties", collection=pieces_ref, offset=2)["items"] == [dict(ref=handle, **all_fields)]
    assert call("Piece_get_properties", piece=handle, properties=["position"])["position"] == [0, 0, 8]
    call("add_pieces", fail=True, model="unknown", pieces=pieces)
    call("add_pieces", fail=True, model=handle, pieces=pieces)
    error = call("add_pieces", fail=True, compact=True, pieces=pieces + [dict(part_id="no-such-part.dat")])
    assert "pieces[2]" in error and "no-such-part.dat" in error and "Expected a known part" in error, error
    error = call("add_pieces", fail=True, pieces=pieces + [dict(part_id="3001.dat", color="red")])
    assert "pieces[2]" in error and "3001.dat" in error and "color must be integer" in error, error
    error = call("add_pieces", fail=True, pieces=[{}])
    assert "pieces[0]" in error and "Missing" in error and "part_id" in error, error
    call("add_pieces", fail=True, compact=1, pieces=pieces)
    assert call("Model_get_parts_list", model=model) == second["parts_list"]
    assert call("Piece_get_properties", piece=handle, properties=["position"])["position"] == [0, 0, 8]
    collection = model_collection("pieces", model=model)
    assert collection == dict(count=3, ref=pieces_ref)
    summary_fields = ["part_id", "color"]
    page = call("Piece_get_properties", collection=pieces_ref, properties=summary_fields, offset=1, limit=2)
    assert page == dict(count=3, items=second["pieces"])
    assert call("Piece_get_properties", collection=pieces_ref, properties=summary_fields, limit=1)["items"] == first["pieces"]
    assert call("Piece_get_properties", collection=pieces_ref, properties=summary_fields, offset=4) == dict(count=3, items=[])
    assert call("Piece_get_properties", collection=pieces_ref, properties=summary_fields, limit=0) == dict(count=3, items=[])
    call("PieceCollection_remove", collection=collection["ref"], piece=removed)
    call("Piece_get_properties", fail=True, piece=removed)
    call("Piece_get_properties", fail=True, pieces=[handle, removed])
    call("PieceCollection_remove", fail=True, collection=pieces_ref, piece=removed)
    assert call("Piece_get_properties", collection=pieces_ref, properties=summary_fields) == dict(count=2, items=second["pieces"])
    assert model_collection("pieces")["count"] == 2
    transform = call("Piece_get_properties", piece=handle, properties=["transform"])["transform"]
    assert transform[-1] == [0, 0, 8, 1]
    call("Piece_set_properties", fail=True, piece=handle, transform=transform[:-1])
    call("Piece_set_properties", fail=True, piece=handle, transform=transform[:3] + [[0, 0]])
    transform[-1][0] = 20
    call("Piece_set_properties", piece=handle, transform=transform)
    assert call("Piece_get_properties", piece=handle, properties=["position"])["position"] == [20, 0, 8]
    changed = dict(position=[20, 10, 8], color=4)
    assert call("Piece_set_properties", piece=handle, **changed) == changed
    call("Piece_set_properties", fail=True, piece=handle, color=14, submodel=model)
    # Pass schema validation, then fail a native setter after changing the color.
    call("Piece_set_properties", fail=True, piece=handle, color=14, part_id="missing-part-9999.dat")
    call("Piece_set_properties", fail=True, piece=handle, transform=transform, position=[3, 2, 1])
    call("Piece_set_properties", fail=True, piece=handle, rotation=[0, 0, 0], rotation_matrix=[row[:3] for row in transform[:3]])
    call("Piece_set_properties", fail=True, piece=handle, selected=False, focused=True)
    for interval in (dict(step_show=2, step_hide=4), dict(step_show=6, step_hide=8),
                     dict(step_hide=4, step_show=2), dict(step_show=7, step_hide=None),
                     dict(step_hide=4, step_show=2)):
        assert call("Piece_set_properties", piece=handle, **interval) == interval
    call("Piece_set_properties", fail=True, piece=handle, step_show=8, step_hide=8)
    call("Piece_set_properties", fail=True, piece=handle, color=14, step_show=0, step_hide=2)
    assert call("Piece_get_properties", piece=handle, properties=list(interval)) == interval
    current = call("Model_save_image", width=96, height=64)
    assert call("Model_save_image", step=2, width=96, height=64) != current
    assert call("Model_get_properties", properties=["current_step"]) == {"current_step": 1}
    call("Model_save_image", fail=True, step=0, width=96, height=64)
    call("Piece_set_properties", piece=handle, step_show=1, step_hide=None)
    assert call("Piece_get_properties", piece=handle, properties=list(changed)) == changed
    assert call("Piece_get_properties", piece=handle)["submodel"] is None
    call("Piece_get_properties", fail=True, piece=removed)
    call("Piece_get_properties", fail=True, piece=model)
    assert call("Model_get_properties")["pieces"] == model_collection("pieces")

    cameras = model_collection("cameras")["ref"]
    pose = dict(collection=cameras, position=[0, -100, 0], target=[0, 0, 0])
    call("CameraCollection_add", fail=True, **pose, projection="bad")
    camera = call("CameraCollection_add", **pose, name=None, projection="orthographic")["ref"]
    camera_fields = dict(projection="perspective", fov_degrees=45)
    assert call("Camera_set_properties", camera=camera, **camera_fields) == camera_fields
    call("Camera_set_properties", fail=True, camera=camera, fov_degrees=50, near_plane=-1)
    assert call("Camera_get_properties", camera=camera, properties=list(camera_fields)) == camera_fields
    assert call("Camera_get_properties", camera=camera)["projection"] == "perspective"
    assert model_collection("cameras", model=model)["ref"] == cameras
    assert call("Camera_get_properties", collection=cameras, properties=[])["items"][0]["ref"] == camera
    call("Camera_set_viewpoint", camera=camera, viewpoint="front")
    assert call("Camera_get_properties", camera=camera, properties=["position"])["position"] == [0, -1250, 0]
    call("Camera_set_viewpoint", camera=camera, position=[0, 0, 50])
    call("Camera_set_viewpoint", camera=camera, position=[0, -20, 0], target=[1, 0, 0], up=[0, 0, 1])
    call("Camera_set_viewpoint", fail=True, camera=camera, position=[0, -20, 0], target=[1, 0, 0])
    call("Camera_set_viewpoint", fail=True, camera=camera, viewpoint="invalid")
    call("Camera_frame", camera=camera, width=96, height=64)
    call("Model_save_image", camera=camera, width=96, height=64)
    call("Model_save_image", fail=True, camera=handle, width=96, height=64)
    call("Camera_frame", fail=True, camera=handle)
    call("CameraCollection_add", fail=True, collection=collection["ref"], position=[0, -10, 0], target=[0, 0, 0])
    call("Model_set_selection", objects=[handle, camera], focus=camera)
    assert call("Model_get_properties", properties=["focus"])["focus"]["ref"] == camera
    lights = model_collection("lights")["ref"]
    lamp = call("LightCollection_add", collection=lights, type="point", position=[10, 20, 30])["ref"]
    light_fields = dict(name="Lamp", type="area", area_shape="disk")
    assert call("Light_set_properties", light=lamp, **light_fields) == light_fields
    call("Light_set_properties", fail=True, light=lamp, name="Changed", povray_area_grid_x=0)
    assert call("Light_get_properties", light=lamp, properties=list(light_fields)) == light_fields
    assert call("Light_get_properties", light=lamp)["position"] == [10, 20, 30]
    selection = call("Model_set_properties", selection=[handle, lamp])["selection"]
    assert selection["count"] == 2
    assert call("Model_get_properties", model=model)["selection"] == selection
    selected = call("Selection_get_objects", selection=selection["ref"])
    assert selected["count"] == 2
    assert {item["ref"] for item in selected["items"]} == {handle, lamp}
    assert dict(ref=lamp, name="Lamp") in selected["items"]
    assert dict(ref=handle, part_id="3020.dat", color=4) in selected["items"]
    assert call("Selection_get_objects", selection=selection["ref"], offset=1, limit=1) == dict(
        count=2, items=selected["items"][1:])
    call("Selection_get_objects", fail=True, selection=pieces_ref)
    call("Piece_get_properties", fail=True, collection=selection["ref"])
    call("Model_set_selection", objects=[], focus=None)
    call("Model_set_selection", fail=True, objects=[model])

    child = call("ModelCollection_add", collection=models, name="Child")["ref"]
    assert child != model
    before = call("Model_get_properties")
    call("Model_set_properties", fail=True, name="Child", current_step=5, selection=[handle])
    assert call("Model_get_properties") == before
    assert call("Model_set_properties", model=child, name="Other", current_step=2) == {
        "name": "Other.ldr", "current_step": 2}
    call("Model_set_properties", model=child, current_step=1, name="Child")
    assert call("File_get_properties", properties=["models"])["models"]["ref"] == models
    assert [item["ref"] for item in call("Model_get_properties", collection=models, properties=[])["items"]] == [model, child]
    child_pieces = model_collection("pieces", model=child)["ref"]
    assert child_pieces != pieces_ref
    assert call("Model_get_properties", models=[child, model], properties=["pieces"]) == [
        dict(ref=child, pieces=dict(ref=child_pieces, count=0)), dict(ref=model, pieces=dict(ref=pieces_ref, count=2))]
    call("Model_save_image", fail=True, model=child, camera=camera, width=96, height=64)
    child_result = call("add_pieces", model=child, pieces=[dict(part_id="3001.dat", step_show=None)])
    child_piece = child_result["pieces"][0]["ref"]
    assert call("Piece_get_properties", pieces=[child_piece, handle, child_piece], properties=[]) == [
        dict(ref=child_piece), dict(ref=handle), dict(ref=child_piece)]
    call("Model_set_properties", fail=True, name="Renamed", selection=[child_piece], current_step=3)
    assert call("Model_get_properties") == before
    call("Piece_set_properties", fail=True, piece=child_piece, color=14, part_id="missing-part-9999.dat")
    assert call("Piece_get_properties", piece=child_piece, properties=["color"]) == {"color": 16}
    assert child_result["model"] == child and child_result["piece_count"] == 1
    call("add_pieces", fail=True, pieces=[dict(part_id=handle)])
    call("add_pieces", fail=True, pieces=[dict(part_id="Model:" + "0" * 24)])
    placed = call("add_pieces", pieces=[dict(part_id=child, position=[80, 0, 0])])["pieces"][0]["ref"]
    assert call("Piece_get_properties", piece=placed)["submodel"]["ref"] == child
    assert call("Model_get_properties", model=child)["pieces"]["ref"] == child_pieces
    assert model_collection("pieces")["count"] == 3 and model_collection("pieces", model=child)["count"] == 1
    cameras_before = model_collection("cameras")
    size = dict(width=96, height=64)
    top = call("Model_save_image", viewpoint="top", path="top.png", **size)
    assert call("Model_save_image", latitude=30, longitude=45, **size) != top
    assert call("Model_save_image", viewpoint="front", **size) != top
    assert model_collection("cameras") == cameras_before
    for invalid in (dict(path="top.png"), dict(path="../escape.png"), dict(path=str(workspace / "bad.png")),
                    dict(path="wrong.jpg"), dict(viewpoint="bad"), dict(latitude=30), dict(longitude=30),
                    dict(viewpoint="top", camera=camera), dict(viewpoint="home", latitude=30, longitude=45)):
        call("Model_save_image", fail=True, **size, **invalid)
    assert (workspace / "top.png").read_bytes() == top
    for path in ("../escape.png", str(workspace / "bad.png"), "wrong.jpg"):
        call("Model_save_image", fail=True, path=path, overwrite=True, **size)
    call("Model_save_image", fail=True, path="top.png", overwrite=1, **size)
    call("Model_save_image", fail=True, path="top.png", overwrite=True, step=0, **size)
    assert (workspace / "top.png").read_bytes() == top
    front = call("Model_save_image", viewpoint="front", path="top.png", overwrite=True, **size)
    assert front != top and (workspace / "top.png").read_bytes() == front
    if sys.platform != "win32":
        link = workspace / "link.png"
        for target in ("top.png", "missing.png"):
            link.symlink_to(workspace / target)
            call("Model_save_image", fail=True, path=link.name, overwrite=True, **size)
            assert link.is_symlink() and (workspace / "top.png").read_bytes() == front
            link.unlink()
    call("Model_save_image", fail=True, width=2049)
    call("Model_save_image", model=model, camera=None, width=96, height=64)
    name = "試験.mpd"
    call("File_save_as", path=name)
    saved = (workspace / name).read_bytes()
    assert b"3001.dat" in saved and b"3020.dat" in saved and b"3002.dat" not in saved
    if sys.platform != "win32":
        link = workspace / "link.ldr"
        link.symlink_to(workspace / name)
        call("File_save_as", fail=True, path=link.name)
        assert link.is_symlink()
        link.unlink()
    for path in (name, "../outside.ldr", str(workspace / "absolute.ldr"), "invalid.py"):
        call("File_save_as", fail=True, path=path)
    assert (workspace / name).read_bytes() == saved
    assert {item.name for item in workspace.iterdir()} == {name, "top.png", "part.png"}
    summary = call("add_pieces", compact=True, model=child, pieces=[dict(part_id="3001.dat")] * 1000)
    assert summary == dict(model=child, added_count=1000, piece_count=1001)
    assert model_collection("pieces", model=child) == dict(ref=child_pieces, count=1001)
    page = call("Piece_get_properties", collection=child_pieces, properties=summary_fields)
    assert page["count"] == 1001 and len(page["items"]) == 100
    assert page["items"][0] == child_result["pieces"][0]
    assert len({item["ref"] for item in page["items"]}) == 100
    assert call("Piece_get_properties", collection=child_pieces, properties=summary_fields, offset=1, limit=2)["items"] == page["items"][1:3]
    tail = call("Piece_get_properties", collection=child_pieces, properties=summary_fields, offset=1000, limit=2)
    assert tail["count"] == 1001 and len(tail["items"]) == 1
    recovered = page["items"][1]["ref"]
    assert call("Piece_get_properties", piece=recovered, properties=["position"])["position"] == [0, 0, 0]
    call("PieceCollection_remove", fail=True, collection=pieces_ref, piece=recovered)
    call("PieceCollection_remove", collection=child_pieces, piece=recovered)
    call("Piece_get_properties", fail=True, piece=recovered)
    assert call("Piece_get_properties", collection=child_pieces, properties=summary_fields, offset=1, limit=1)["items"] == page["items"][2:3]
    assert call("Piece_get_properties", collection=child_pieces, properties=summary_fields, offset=999) == dict(count=1000, items=tail["items"])
    # Removing a model expires its handles and live views, including the selection.
    duplicate = call("ModelCollection_duplicate", collection=models, model=model, name="Copy")["ref"]
    copied = call("Model_get_properties", model=duplicate)
    assert copied["pieces"]["count"] == 3
    copies = {}
    for key in ("pieces", "cameras", "lights"):
        copies[key] = call(f"{key[:-1].title()}_get_properties", collection=copied[key]["ref"], properties=[])["items"][0]["ref"]
    call("ModelCollection_remove", collection=models, model=duplicate)
    call("Model_get_properties", fail=True, model=duplicate)
    for key in copies:
        call(f"{key[:-1].title()}_get_properties", fail=True, collection=copied[key]["ref"])
    call("Selection_get_objects", fail=True, selection=copied["selection"]["ref"])
    call("Piece_get_properties", fail=True, piece=copies["pieces"])
    call("Camera_get_properties", fail=True, camera=copies["cameras"])
    call("Light_get_properties", fail=True, light=copies["lights"])
    assert model_collection("pieces", model=model)["ref"] == pieces_ref

    call("CameraCollection_remove", collection=cameras, camera=camera)
    call("LightCollection_remove", collection=lights, light=lamp)
    call("Camera_get_properties", fail=True, camera=camera)
    call("Light_get_properties", fail=True, light=lamp)
    camera = call("CameraCollection_add", **pose)["ref"]
    lamp = call("LightCollection_add", collection=lights, type="point", position=[1, 2, 3])["ref"]
    other_camera = call("CameraCollection_add", **pose)["ref"]
    other_lamp = call("LightCollection_add", collection=lights, type="point", position=[4, 5, 6])["ref"]
    refs = [handle, second["pieces"][0]["ref"]]
    for cls, objects, values in (
        ("Piece", refs, dict(color=7, step_show=1)),
        ("Camera", [camera, other_camera], dict(fov_degrees=50)),
        ("Light", [lamp, other_lamp], dict(position=[1, 2, 3])),
    ):
        plural = cls.lower() + "s"
        result = call(f"{cls}_set_properties", **{plural: objects}, **values)
        assert result == [dict(ref=ref, **values) for ref in objects]
        assert call(f"{cls}_get_properties", **{plural: objects}, properties=list(values)) == result
    for invalid in (dict(pieces=[]), dict(pieces=refs, piece=handle), {}, dict(pieces=[handle, handle]),
                    dict(pieces=[handle, removed]), dict(pieces=[handle, camera]), dict(pieces=[handle, child_piece]),
                    dict(pieces=refs, focused=True)):
        call("Piece_set_properties", fail=True, color=14, **invalid)
    call("Piece_set_properties", piece=refs[1], step_hide=3)
    # Only the second object rejects this step. Both objects must roll back.
    call("Piece_set_properties", fail=True, pieces=refs, color=14, step_show=4)
    for ref in refs:
        assert call("Piece_get_properties", piece=ref, properties=["color", "step_show"]) == dict(color=7, step_show=1)

    first_change = dict(piece=handle, color=14)
    for invalid in ([first_change, dict(piece=refs[1], step_show=4)],
                    [first_change, dict(piece=refs[1], color="red")],
                    [first_change, dict(piece=refs[1], submodel=child)],
                    [first_change, dict(piece=refs[1])], [first_change, dict(color=4)],
                    [first_change, dict(piece=handle, color=4)], [first_change, refs[1]],
                    [first_change, dict(piece=child_piece, color=4)], [first_change, dict(piece=camera, color=4)],
                    [dict(piece=ref, focused=True) for ref in refs]):
        call("Piece_set_properties", fail=True, pieces=invalid)
        assert call("Piece_get_properties", piece=handle, properties=["color"]) == dict(color=7)
    call("Piece_set_properties", fail=True, pieces=[first_change], color=4)
    for cls, objects, changes in (
        ("Piece", refs, [dict(position=[1, 2, 3]), dict(color=4, step_show=2)]),
        ("Camera", [other_camera, camera], [dict(fov_degrees=55), dict(fov_degrees=60)]),
        ("Light", [other_lamp, lamp], [dict(position=[4, 5, 6]), dict(name="Updated")]),
    ):
        key = cls.lower()
        updates = [{key: ref, **values} for ref, values in zip(objects, changes)]
        result = call(f"{cls}_set_properties", **{key + "s": updates})
        assert result == [dict(ref=ref, **values) for ref, values in zip(objects, changes)]
        for ref, values in zip(objects, changes):
            assert call(f"{cls}_get_properties", **{key: ref}, properties=list(values)) == values

    for cls, token, obj in (("Piece", child_pieces, child_piece), ("Camera", cameras, camera), ("Light", lights, lamp)):
        call(f"{cls}Collection_clear", collection=token)
        assert call(f"{cls}_get_properties", collection=token) == dict(count=0, items=[])
        call(f"{cls}_get_properties", fail=True, **{cls.lower(): obj})
    call("Piece_get_properties", fail=True, piece=tail["items"][0]["ref"])
    assert model_collection("pieces")["count"] == 3
    call("ModelCollection_remove", collection=models, model=model)
    assert model_collection("pieces") == dict(ref=child_pieces, count=0)
    call("ModelCollection_remove", fail=True, collection=models, model=child)
    assert call("add_pieces", pieces=[dict(part_id="3001.dat")])["model"] == child

    fresh = call("File_new")["main_model"]["ref"]
    assert fresh != child and model_collection("pieces")["count"] == 0
    call("File_save", fail=True)
    call("Model_get_properties", fail=True, model=child)
    call("Model_get_properties", fail=True, collection=models)
    call("Piece_get_properties", fail=True, collection=child_pieces)
    assert call("get_part", part_id="3001.dat")["ref"] == part["ref"]
    unsaved = call("add_pieces", pieces=[dict(part_id="3020.dat")])["pieces"][0]["ref"]
    (workspace / "bad.ldr").write_bytes(b"LeoCAD unsupported")
    for path in ("bad.ldr", "missing.ldr", "../escape.ldr", str(workspace / name), "invalid.txt"):
        call("File_open", fail=True, path=path)
    assert call("Piece_get_properties", piece=unsaved, properties=["part_id"]) == {"part_id": "3020.dat"}
    assert call("File_get_properties")["main_model"]["ref"] == fresh

    opened = call("File_open", path=name)["main_model"]["ref"]
    assert opened != fresh and model_collection("pieces")["count"] == 3
    call("Piece_get_properties", fail=True, piece=unsaved)
    call("Model_get_properties", fail=True, model=fresh)
    placed = call("add_pieces", pieces=[dict(part_id="3002.dat")])["pieces"][0]["ref"]
    assert call("File_save") is True and b"3002.dat" in (workspace / name).read_bytes()
    assert call("Piece_get_properties", piece=placed)["part_id"] == "3002.dat"
    assert call("File_open", path=name)["main_model"]["ref"] != opened
    assert model_collection("pieces")["count"] == 4
    call("Piece_get_properties", fail=True, piece=placed)
    if sys.platform != "win32":
        original = workspace / name
        original.rename(workspace / "moved.mpd")
        original.symlink_to(workspace / "moved.mpd")
        call("File_open", fail=True, path=name)
        call("File_save", fail=True)
        assert original.is_symlink() and model_collection("pieces")["count"] == 4

    def placement_line(part_id):
        return f"0 Test\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 {part_id}\n"

    (workspace / "local.ldr").write_text(placement_line("3001.dat"))
    (workspace / "nested.ldr").write_text(placement_line("local.ldr"))
    call("File_open", path="nested.ldr")
    assert call("Model_get_properties", properties=["bounds"])["bounds"] == part["bounds"]
    (workspace.parent / "outside.ldr").write_text(placement_line("3001.dat"))
    call("File_open", fail=True, path="../outside.ldr")
    (workspace / "external.ldr").write_text(placement_line("../outside.ldr"))
    call("File_open", path="external.ldr")
    assert call("Model_get_properties", properties=["bounds"])["bounds"] == part["bounds"]
    assert send("shutdown")["result"] is None
    assert "error" in send("tools/list")
    send("notifications/exit", request_id=None)
    # Leave stdin open so EOF cannot mask a broken exit notification.
    assert process.wait(timeout=10) == 0
    assert process.stdout.read() == b""


def check_native_quit(app, library, workspace, partial):
    # Ask only this test instance to quit. Keep stdin open.
    with subprocess.Popen([app, "--mcp", "-l", library], cwd=workspace,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        timer = Timer(20, process.kill)
        timer.start()
        try:
            process.stdin.write(b'{\n' + partial)
            process.stdin.flush()
            assert json.loads(process.stdout.readline())["error"]["code"] == -32700
            if sys.platform == "win32":
                import ctypes
                # Qt maps WM_QUIT on the main thread to QCoreApplication::quit().
                script = (f"(Get-Process -Id {process.pid}).Threads | Sort-Object StartTime | "
                          "Select-Object -First 1 -ExpandProperty Id")
                thread = int(subprocess.check_output(["powershell.exe", "-NoProfile", "-Command", script],
                                                     timeout=10))
                if not ctypes.windll.user32.PostThreadMessageW(thread, 0x0012, 0, 0):
                    raise ctypes.WinError()
            else:
                script = ("ObjC.import('AppKit'); "
                          f"$.NSRunningApplication.runningApplicationWithProcessIdentifier({process.pid}).terminate")
                result = subprocess.check_output(["osascript", "-l", "JavaScript", "-e", script], timeout=5)
                assert result.strip() == b"true", result
            assert process.wait(timeout=5) == 0
        finally:
            timer.cancel()
            if process.poll() is None:
                process.kill()


if __name__ == "__main__":
    app, library = (str(Path(arg).resolve()) for arg in sys.argv[1:])
    with TemporaryDirectory() as directory, TemporaryFile() as log:
        workspace = Path(directory) / "workspace"
        workspace.mkdir()
        if sys.platform in ("darwin", "win32") and not os.environ.get("QT_QPA_PLATFORM"):
            for partial in (b"", b'{"jsonrpc":'):
                check_native_quit(app, library, workspace, partial)
        eof = subprocess.run([app, "--mcp", "-l", library], cwd=workspace, input=b"",
                             capture_output=True, timeout=15, check=True)
        assert not eof.stdout
        # A single read can contain several requests and an unterminated final line.
        batch = subprocess.run([app, "--mcp", "-l", library], cwd=workspace, input=b"{\n{}\n{",
                               capture_output=True, timeout=15, check=True)
        codes = [json.loads(line)["error"]["code"] for line in batch.stdout.splitlines()]
        assert codes == [-32700, -32600, -32700], codes
        # Exercise direct stdout from the CLI as well as a nonfatal warning.
        version = subprocess.run([app, "--mcp", "--version"], capture_output=True, timeout=15, check=True)
        assert not version.stdout and b"LeoCAD" in version.stderr
        conflict = subprocess.run([app, "--mcp", "project.ldr"], capture_output=True, timeout=15)
        assert conflict.returncode and not conflict.stdout and b"--mcp" in conflict.stderr
        with subprocess.Popen([app, "--mcp", "-l", library, "--camera", "test", "--viewpoint", "front"],
                              cwd=workspace, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log) as process:
            timer = Timer(60, process.kill)
            timer.start()
            try:
                check(process, workspace)
            finally:
                timer.cancel()
                if process.poll() is None:
                    process.kill()
                log.seek(0)
                diagnostics = log.read()
                print(diagnostics.decode(errors="replace"), file=sys.stderr)
            assert b"--viewpoint" in diagnostics and b"MCP request exceeds" in diagnostics
