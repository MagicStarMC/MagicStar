"""Normalize cached Mojang protocol facts; never fetch or execute a schema."""

from collections import Counter
import hashlib
import json
from pathlib import Path
import re


SCALARS = {"boolean": "bool8", "float": "f32le"}
IGNORED = {"$schema", "$id", "description", "title", "$metaProperties", "x-format-version",
           "x-minecraft-version", "x-protocol-version", "x-ordinal-index"}
MODELLED = {"type", "$ref", "properties", "required", "enum", "minimum", "maximum",
            "x-underlying-type", "x-serialization-options", "x-enum-binary-value"}
SCHEMA_REF = re.compile(r"\./([^/\\]+\.json)")


def wire_type(raw):
    kind = raw.get("x-underlying-type")
    options = set(raw.get("x-serialization-options", ())) - {"Enum-as-Value"}
    if kind in SCALARS and not options:
        return SCALARS[kind]
    match = re.fullmatch(r"(u?)int(8|16|32|64)", kind or "")
    if match:
        unsigned, width = match.groups()
        if options == {"Compression"} and width in ("32", "64"):
            return ("vu" if unsigned else "zi") + width
        if not options or options == {"Big Endian"}:
            return ("u" if unsigned else "i") + width + ("be" if options else "le")
    return None


def normalize(raw, context, rules):
    result = {"kind": "opaque"}
    if "$ref" in raw:
        match = SCHEMA_REF.fullmatch(raw["$ref"])
        if match:
            result = {"kind": "ref", "target": match[1]}
    elif "enum" in raw:
        labels = raw["enum"]
        values = raw.get("x-enum-binary-value", rules.get("enum_values", {}).get(context))
        if values is not None and (len(values) != len(labels) or any(type(value) is not int for value in values)):
            return {"kind": "enum", "labels": labels, "values": None, "wire": wire_type(raw),
                    "unmodelled": {"x-enum-binary-value": values}}
        result = {"kind": "enum", "labels": labels, "values": values}
    elif raw.get("type") == "object" and "properties" in raw:
        required = set(raw.get("required", ()))
        fields = []
        for name, field in raw["properties"].items():
            key = f"{context}/{name}"
            presence = "required" if name in required else rules.get("presence", {}).get(key, "unknown")
            field_type = normalize(field, key, rules)
            fields.append({"name": name, "ordinal": field.get("x-ordinal-index"),
                           "presence": presence, "type": field_type})
        ordinals = [field["ordinal"] for field in fields]
        ordered = all(type(i) is int for i in ordinals) and sorted(ordinals) == list(range(len(fields)))
        result = {"kind": "struct", "ordered": ordered and required <= raw["properties"].keys(),
                  "fields": sorted(fields, key=lambda f: (f["ordinal"] is None, f["ordinal"], f["name"]))
                            if ordered else sorted(fields, key=lambda f: f["name"])}
    elif "oneOf" in raw:
        result = {"kind": "union", "variants": [normalize(alt, context, rules) for alt in raw["oneOf"]]}
    elif raw.get("type") == "array" and isinstance(raw.get("items"), dict):
        result = {"kind": "array", "element": normalize(raw["items"], context + "[]", rules)}
    elif wire_type(raw):
        result = {"kind": "scalar"}
    annotations = {k: v for k, v in raw.items() if k not in IGNORED | MODELLED}
    if result["kind"] in {"union", "array"}:
        annotations.pop("oneOf" if result["kind"] == "union" else "items", None)
    for key in ("x-underlying-type", "x-serialization-options"):
        if key in raw and not wire_type(raw):
            annotations[key] = raw[key]
    result.update(wire=wire_type(raw), minimum=raw.get("minimum"), maximum=raw.get("maximum"))
    if annotations or result["kind"] == "opaque":
        result["unmodelled"] = annotations | {k: raw[k] for k in ("type", "x-underlying-type", "x-serialization-options", "$ref")
                                                if k in raw and result["kind"] == "opaque"}
    return result


def read_mojang(directory: Path, pins: dict, overrides: dict):
    directory = directory / "json" if (directory / "json").is_dir() else directory
    digest = hashlib.sha256()
    raw_types, packets = {}, {}
    version = None
    release = None
    for path in sorted(directory.glob("*.json"), key=lambda file: file.name):
        blob = path.read_bytes().replace(b"\r\n", b"\n")
        digest.update(path.name.encode() + b"\0" + hashlib.sha256(blob).digest())
        raw = json.loads(blob)
        found = raw.get("x-protocol-version")
        if type(found) is not int or not 0 < found <= 0x7fffffff or (version is not None and version != found):
            raise ValueError(f"{path}: invalid or mixed protocol versions")
        version, release = found, raw.get("x-minecraft-version")
        raw_types[path.name] = raw
        identifier = raw.get("$metaProperties", {}).get("[cereal:packet]")
        if identifier is not None:
            if type(identifier) is not int or not 0 <= identifier < 1024 or identifier in packets:
                raise ValueError(f"{path}: invalid or duplicate packet ID {identifier}")
            packets[identifier] = {"name": raw["title"], "root": path.name}
    if version is None or not packets:
        raise ValueError(f"{directory}: no Mojang packet definitions")
    pin = pins.get(str(version), {})
    fingerprint = digest.hexdigest()
    if pin and fingerprint != pin["manifest_sha256"]:
        raise ValueError(f"protocol {version}: JSON manifest differs from the pinned snapshot ({fingerprint})")
    rules = overrides.get(str(version), {}) if pin else {}
    types = {name: normalize(raw, name, rules) for name, raw in raw_types.items()}
    return {"ir_version": 1, "protocol": version, "release": release, "source": {
        "kind": "mojang_json", "commit": pin.get("commit"), "manifest_sha256": fingerprint,
        "files": len(types), "pinned": bool(pin)}, "packets": packets, "types": types}


def expanded(ir, node, trail=()):
    """Expand transitive wire meaning without interpreting unreviewed variants."""
    if len(trail) > 48:
        return {"kind": "opaque", "reason": "reference depth"}
    node = dict(node)
    if node["kind"] == "ref":
        key = node["target"]
        target = ir["types"].get(key)
        if target is None or key in trail:
            return {"kind": "opaque", "reason": "unresolved or recursive ref", "target": key}
        value = expanded(ir, target, (*trail, key))
        for name in ("wire", "minimum", "maximum"):
            if node.get(name) is not None:
                value[name] = node[name]
        if "unmodelled" in node:
            value["unmodelled"] = value.get("unmodelled", {}) | node["unmodelled"]
        return value
    if node["kind"] == "struct":
        node["fields"] = [dict(field, type=expanded(ir, field["type"], trail)) for field in node["fields"]]
    if node["kind"] == "union":
        node["variants"] = [expanded(ir, v, trail) for v in node["variants"]]
    if node["kind"] == "array":
        node["element"] = expanded(ir, node["element"], trail)
    return node


def complete(node):
    if "unmodelled" in node:
        return False
    match node["kind"]:
        case "scalar":
            return node["wire"] is not None
        case "enum":
            return node["wire"] is not None and node["values"] is not None
        case "struct":
            return node["ordered"] and all(f["presence"] in {"required", "bool8"} and complete(f["type"])
                                           for f in node["fields"])
    return False


def identity_sensitive(node):
    return (node["kind"] == "struct" and any(
        re.search(r"\b(?:registry|runtime id|block id|item id|actor type|palette|sound event)\b", f["name"], re.I)
        or identity_sensitive(f["type"]) for f in node["fields"]))


def changes(source, target):
    if source == target:
        return []
    if source["kind"] != "struct" or target["kind"] != "struct":
        return ["type_or_domain_changed"]
    old = {f["name"]: f for f in source["fields"]}
    new = {f["name"]: f for f in target["fields"]}
    return ([f"removed:{name}" for name in sorted(old.keys() - new.keys())] +
            [f"added:{name}" for name in sorted(new.keys() - old.keys())] +
            [f"changed:{name}" for name in sorted(old.keys() & new.keys()) if old[name] != new[name]])


def compare(source, target, reviewed):
    left, right = source["packets"], target["packets"]
    rows = []
    for identifier in sorted(left.keys() | right.keys()):
        a, b = left.get(identifier), right.get(identifier)
        name = (a or b)["name"]
        approved = a and b and name in reviewed.get(str(source["protocol"]), []) and name in reviewed.get(str(target["protocol"]), [])
        approved = bool(approved and source["source"]["pinned"] and target["source"]["pinned"])
        delta = []
        if not a or not b:
            category, reason = "unsupported_or_new", "source_only" if a else "target_only"
        elif a["name"] != b["name"]:
            category, reason = "semantic_or_registry_delta", "packet ID/name mismatch"
        else:
            old = expanded(source, source["types"][a["root"]])
            new = expanded(target, target["types"][b["root"]])
            delta = changes(old, new)
            if not complete(old) or not complete(new):
                category, reason = "semantic_or_registry_delta", "wire or domain evidence incomplete"
            elif (identity_sensitive(old) or identity_sensitive(new)) and not approved:
                category, reason = "semantic_or_registry_delta", "identity semantics require review"
            elif old == new:
                category, reason = "byte_identical", "equal normalized wire and accepted domain"
            else:
                category, reason = "structural_delta", "different fully described wire or value domain"
        rows.append({"id": identifier, "name": name, "category": category, "reason": reason,
                     "changes": delta, "reviewed_for_generation": approved and category in
                     {"byte_identical", "structural_delta"}})
    return {"source": source["protocol"], "target": target["protocol"],
            "counts": dict(sorted(Counter(row["category"] for row in rows).items())), "packets": rows}
