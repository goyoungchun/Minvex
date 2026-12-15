"""Compare the installed Draft 2020-12 schemas with their public C++ file loaders."""

import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from jsonschema import Draft202012Validator, ValidationError, validators


def check_utf8(validator, limit, value, schema):
    if isinstance(value, str) and len(value.encode("utf-8")) > limit:
        yield ValidationError(f"Exceeded {limit} UTF-8 bytes")


ByteValidator = validators.extend(Draft202012Validator, {"x-minvex-maxUtf8Bytes": check_utf8})
# Expected acceptance by standard schema, schema + byte checks, then C++.
VALID = (True, True, True)
INVALID = (False, False, False)
BYTE_LIMIT = (True, False, False)
LOADER_ONLY = (True, True, False)

# Module, maximum file MiB, minimal valid document. Keep expectations independent
# of the installed manifest and schema so a changed limit cannot bless itself.
CASES = {
    "ProjectProfile": ("project_profile", 1, dict(scene=dict(factory="rack"), required=["app"],
        instances=[dict(id="power", component="app", factory="meter",
                        writes=[dict(object="rack", property="scale.y")])])),
    "DataBindings": ("data_binding", 4, dict(bindings=[
        dict(channel="power", object="rack", property="scale.y")])),
    "Behavior": ("behavior", 1, dict(steps=[
        dict(id="ready", at=0, actions=[dict(kind="text", key="label", text="Ready")])])),
    "Measurements": ("interaction", 4, dict(items=[
        dict(kind="distance", label="width", points=[[0, 0, 0], [1, 0, 0]])])),
    "TimelineInputs": ("timeline", 4, dict(inputs=[
        dict(time=0, name="pick", objectKey="rack", value=1)])),
    "Exchange": ("exchange", 64, dict(source="IFC", unit="m", metersPerUnit=1, nodes=[
        dict(name="panel", kind="part", parent=None, bounds=[[0, 0, 0], [1, 1, 0]],
             vertices=[[0, 0, 0], [1, 0, 0], [0, 1, 0]], indices=[0, 1, 2])])),
    "Field": ("field", 32, dict(quantity="temperature", unit="K", seconds=0, size=[1, 1, 1],
                              origin=[0, 0, 0], spacing=[1, 1, 1], samples=[300])),
}

# Dot paths use the first element of each array.
TEXT_FIELDS = {
    "ProjectProfile": {"instances.id": 128, "instances.factory": 128, "instances.writes.object": 128,
                       "appearance": 128},
    "DataBindings": {"bindings.channel": 128, "bindings.object": 128},
    "Behavior": {"steps.id": 128, "steps.actions.key": 128, "steps.actions.text": 16384},
    "Measurements": {"items.label": 1024},
    "TimelineInputs": {"inputs.name": 128, "inputs.objectKey": 128},
    "Exchange": {"unit": 128, "nodes.kind": 128, "nodes.name": 1024},
}

EXAMPLES = {
    "ProjectProfile": [f"Profiles/{kind}/minvex.profile.json" for kind in ("rack", "gallery", "stop")],
    "DataBindings": ["rack.bindings.json", "Profiles/rack/bindings.json", "Profiles/stop/bindings.json"],
    "Behavior": ["rack.behavior.json", "rack.scene.behavior.json",
                 "Profiles/gallery/guide.json", "Profiles/stop/traffic.json"],
    "Exchange": ["pavilion.ifc.json"],
    "Field": ["field.json"],
}


def replace(doc, path, value):
    result = copy.deepcopy(doc)
    node = result
    *parents, key = path.split(".")
    for parent in parents:
        node = node[parent][0]
    if value is None:
        del node[key]
    else:
        node[key] = value
    return result


def cases(name, doc):
    yield "valid", doc, VALID
    yield "wrong-version", dict(doc, version=2), INVALID
    yield "noninteger-token", dict(doc, version=1.0), LOADER_ONLY
    yield "unknown-field", dict(doc, typo=1), INVALID
    for key in doc:
        yield "missing-" + key, replace(doc, key, None), INVALID
    for path, limit in TEXT_FIELDS.get(name, {}).items():
        for count in (limit-1, limit, limit+1):
            # Keep the number of characters below maxLength even at limit+1.
            mixed = "a" * (count-3) + "한"
            yield f"{path}-{count}-bytes", replace(doc, path, mixed), VALID if count <= limit else BYTE_LIMIT
        yield path + "-too-long", replace(doc, path, "a" * (limit+1)), INVALID
        yield path + "-nul", replace(doc, path, "a\0b"), INVALID

    if name == "ProjectProfile":
        item = doc["instances"][0]
        yield "empty-appearance", dict(doc, appearance=""), INVALID
        yield "nonstring-appearance", dict(doc, appearance=1), INVALID
        yield "duplicate-id", dict(doc, instances=[item, dict(item, writes=[])]), LOADER_ONLY
        yield "unknown-dependency", replace(doc, "instances.dependencies", ["absent"]), LOADER_ONLY
        yield "cycle", replace(doc, "instances.dependencies", ["power"]), LOADER_ONLY
        yield "both-scene-kinds", dict(doc, scene=dict(factory="rack", file="input.json")), INVALID
        yield "outside-root", replace(doc, "instances.settings", "../outside.json"), INVALID
        yield "absolute-path", replace(doc, "instances.input", "C:/outside.json"), INVALID
        yield "overlap", dict(doc, optional=["app"]), LOADER_ONLY
        yield "undeclared", dict(doc, required=[]), LOADER_ONLY
        yield "writer-conflict", dict(doc, instances=[item, dict(item, id="other")]), LOADER_ONLY
        yield "instance-limit", dict(doc, instances=[dict(item, writes=[], id=str(i))
                                                     for i in range(129)]), INVALID
    elif name == "DataBindings":
        yield "reserved-channel", replace(doc, "bindings.channel", "time"), INVALID
        yield "duplicate-write", dict(doc, bindings=doc["bindings"]*2), LOADER_ONLY
        yield "binding-limit", dict(doc, bindings=[dict(doc["bindings"][0], object=str(i))
                                                   for i in range(4097)]), INVALID
    elif name == "Behavior":
        yield "missing-action-kind", replace(doc, "steps.actions.kind", None), INVALID
        yield "no-trigger", replace(doc, "steps.at", None), INVALID
        yield "unknown-step", replace(doc, "steps.next", "absent"), LOADER_ONLY
        yield "step-limit", dict(doc, steps=[dict(doc["steps"][0], id=str(i), at=i)
                                            for i in range(257)]), INVALID
    elif name == "Measurements":
        yield "missing-label", replace(doc, "items.label", None), INVALID
        yield "coincident", replace(doc, "items.points", [[0, 0, 0]]*2), LOADER_ONLY
        yield "item-limit", dict(doc, items=doc["items"]*1025), INVALID
    elif name == "TimelineInputs":
        yield "empty-key", replace(doc, "inputs.objectKey", ""), VALID
        yield "decreasing-time", dict(doc, inputs=[dict(doc["inputs"][0], time=1), *doc["inputs"]]), LOADER_ONLY
        yield "input-limit", dict(doc, inputs=doc["inputs"]*4097), INVALID
    elif name == "Exchange":
        group = dict(name="group", kind="assembly", parent=None)
        yield "no-mesh", dict(doc, nodes=[group]), INVALID
        yield "opening-mesh", replace(doc, "nodes.kind", "IfcOpeningElement"), INVALID
        yield "missing-bounds", replace(doc, "nodes.bounds", None), INVALID
        yield "bad-index", replace(doc, "nodes.indices", [0, 1, 3]), LOADER_ONLY
        yield "node-limit", dict(doc, nodes=[*doc["nodes"], *([group]*4096)]), INVALID
    elif name == "Field":
        yield "wrong-unit", dict(doc, unit="m/s"), INVALID
        yield "velocity", dict(doc, quantity="velocity", unit="m/s", samples=[[1, 0, 0]]), VALID
        yield "sample-count", dict(doc, size=[2, 1, 1]), LOADER_ONLY
        yield "side-limit", dict(doc, size=[513, 1, 1], samples=[1]*513), INVALID


def inputs(name, doc, limit, examples, path):
    for filename in EXAMPLES.get(name, []):
        raw = (examples / filename).read_bytes()
        if name == "ProjectProfile":
            for sibling in (examples / filename).parent.glob("*.json"):
                if sibling.name != "minvex.profile.json":
                    (path.parent / sibling.name).write_bytes(sibling.read_bytes())
        path.write_bytes(raw)
        yield filename, json.loads(raw), VALID
    for label, value, expected in cases(name, doc):
        path.write_bytes(json.dumps(value, ensure_ascii=False).encode("utf-8"))
        yield label, value, expected
    # Whitespace preserves the parsed value and tests file size independently
    # of the number of entries or the length of any one string.
    path.write_bytes(json.dumps(doc).encode("utf-8"))
    for size, label, result in [(limit, "file-limit", VALID), (limit+1, "file-overflow", BYTE_LIMIT)]:
        with path.open("ab") as out:
            out.write(b" " * (size - out.tell()))
        yield label, doc, result


def compare(probe, data, folder):
    manifest = json.loads((data / "sdk-manifest.json").read_bytes())
    modules = manifest["pluginCatalog"]["modules"]
    declared = sorted((k, f) for k, module in modules.items() for f in module["schemas"])
    expected = sorted((module, name + ".schema.json") for name, (module, _, _) in CASES.items())
    if declared != expected:
        raise ValueError(f"Unexpected installed module/schema mapping: {declared}")

    examples = data / "examples/SdkConsumer"
    path = folder / "input.json"
    for name, (module, mib, body) in CASES.items():
        schema = json.loads((examples / (name + ".schema.json")).read_bytes())
        Draft202012Validator.check_schema(schema)
        standard, byte_checked = Draft202012Validator(schema), ByteValidator(schema)
        limit = mib * 1024 * 1024
        if schema.get("x-minvex-maxFileBytes") != limit:
            raise ValueError(f"{name}: expected a file limit of {mib} MiB")
        doc = dict(format="Minvex" + name, version=1, **body)
        for label, value, want in inputs(name, doc, limit, examples, path):
            raw = standard.is_valid(value)
            extra = path.stat().st_size <= limit and byte_checked.is_valid(value)
            status = subprocess.check_output([probe, name], cwd=folder, text=True, timeout=60).strip()
            if status not in ("accepted", "invalid"):
                raise ValueError(f"{name}/{label}: unknown probe result {status}")
            actual = (raw, extra, status == "accepted")
            yield dict(module=module, schema=name, case=label, standard=raw, byteChecked=extra,
                       loader=actual[2], expected=want, passed=actual == want)


def main():
    probe, data, output = (Path(p).resolve() for p in sys.argv[1:])
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        rows = list(compare(probe, data, Path(folder)))
    output.write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")
    failures = [row for row in rows if not row["passed"]]
    for row in failures:
        print(row)
    print(f"Checked {len(CASES)} installed schemas and {len(rows)} cases, {len(failures)} failures.")
    return int(bool(failures))


if __name__ == "__main__":
    sys.exit(main())
