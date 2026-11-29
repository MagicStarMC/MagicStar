"""Emit SDK-free C++20 bodies and a standalone regression executable."""

import re

from schema import complete, expanded


def identifier(name):
    words = re.findall(r"[a-zA-Z0-9]+", name)
    if not words:
        raise ValueError(f"unusable C++ name: {name!r}")
    return "_".join(w.lower() for w in words)


def member(name):
    return "field_" + identifier(name)


def scalar(node):
    wire = node["wire"]
    if wire == "bool8":
        return "bool", "boolean"
    if wire == "f32le":
        return "float", "floating"
    match = re.fullmatch(r"(vu|zi|u|i)(8|16|32|64)(le|be)?", wire)
    kind, width, order = match.groups()
    cpp = f"std::{'' if kind in {'zi', 'i'} else 'u'}int{width}_t"
    return cpp, f"compressed<{cpp}>" if kind in {"vu", "zi"} else f"fixed<{cpp}, {'true' if order == 'be' else 'false'}>"


def literal(value):
    if type(value) not in (int, float) or int(value) != value:
        raise ValueError(f"unsupported C++ integral constant: {value!r}")
    value = int(value)
    if value == -(1 << 63):
        return "(-9223372036854775807LL - 1)"
    return str(value) + ("ULL" if value >= 1 << 63 else "LL")


def guard(node, expr):
    if node["kind"] == "enum":
        return " || ".join(f"{expr} == {literal(value)}" for value in node["values"]) or "false"
    cpp, _ = scalar(node)
    checks = []
    for label, op in (("minimum", ">="), ("maximum", "<=")):
        bound = node.get(label)
        if bound is None or (label == "minimum" and bound == 0 and cpp.startswith("std::uint")):
            continue
        checks.append(f"{expr} {op} {literal(bound)}")
    return " && ".join(checks) or "true"


def emit_type(name, node, blocks):
    if node["kind"] != "struct":
        cpp, _ = scalar(node)
        if node["kind"] == "scalar":
            return cpp
        labels = ["value_" + identifier(label) for label in node["labels"]]
        if len(labels) != len(set(labels)):
            raise ValueError(f"{name}: C++ enumerator collision")
        values = ", ".join(f"{label} = {literal(value)}" for label, value in zip(labels, node["values"]))
        blocks.append(f"enum class {name} : {cpp} {{ {values} }};")
        return name

    if len({member(f["name"]) for f in node["fields"]}) != len(node["fields"]):
        raise ValueError(f"{name}: C++ member collision")
    fields, reads, writes = [], [], []
    for f in node["fields"]:
        key, typ = member(f["name"]), f["type"]
        cpp = emit_type(name + "_" + key, typ, blocks)
        optional = f["presence"] == "bool8"
        access = f"value.{key}"
        fields.append(f"    {'std::optional<' + cpp + '>' if optional else cpp} {key}{{}};")
        expr = f"(*{access})" if optional else access
        if typ["kind"] == "struct":
            read, write = [f"if (!read_fields(wire, {expr})) return false;"], [f"if (!write_fields(wire, {expr})) return false;"]
        else:
            scalar_cpp, method = scalar(typ)
            read = []
            if typ["kind"] == "enum":
                raw = key + "_raw"
                read.extend([f"{scalar_cpp} {raw}{{}};", f"if (!wire.{method}({raw})) return false;",
                             f"if (!({guard(typ, raw)})) return false;", f"{expr} = static_cast<{cpp}>({raw});"])
                write_expr = f"static_cast<{scalar_cpp}>({expr})"
            else:
                read.append(f"if (!wire.{method}({expr})) return false;")
                if guard(typ, expr) != "true":
                    read.append(f"if (!({guard(typ, expr)})) return false;")
                write_expr = expr
            condition = guard(typ, write_expr)
            write = [f"if (!({condition}) || !wire.{method}({write_expr})) return false;" if condition != "true"
                     else f"if (!wire.{method}({write_expr})) return false;"]
        if optional:
            flag = key + "_present"
            reads.extend([f"bool {flag}{{}};", f"if (!wire.boolean({flag})) return false;", f"if ({flag}) {{",
                          f"    {access}.emplace();", *("    " + line for line in read), "}"])
            writes.extend([f"if (!wire.boolean({access}.has_value())) return false;", f"if ({access}) {{",
                           *("    " + line for line in write), "}"])
        else:
            reads.extend(read)
            writes.extend(write)
    blocks.append("\n".join([f"struct {name} {{", *fields, "};",
        f"inline bool read_fields(codegen::Reader& {'wire' if reads else ''}, {name}& {'value' if reads else ''}) {{",
        *("    " + line for line in reads), "    return true;", "}",
        f"inline bool write_fields(codegen::Writer& {'wire' if writes else ''}, const {name}& {'value' if writes else ''}) {{",
        *("    " + line for line in writes), "    return true;", "}"]))
    return name


def project_fields(old, new, old_expr, new_expr, constants=(), versions=()):
    before = {f["name"]: f for f in old["fields"]}
    after = {f["name"]: f for f in new["fields"]}
    code = []
    for name, field in before.items():
        if name not in after:
            if field["presence"] != "bool8":
                raise ValueError(f"no approved removal policy for {name}")
            code.append(f"if ({old_expr}.{member(name)}) return false;")
    for name, field in after.items():
        if name not in before:
            if field["presence"] == "bool8":
                continue  # No information exists to populate a new optional field.
            raise ValueError(f"no approved default for {name}")
        source_field = before[name]
        a, b = source_field["type"], field["type"]
        old_value, new_value = f"{old_expr}.{member(name)}", f"{new_expr}.{member(name)}"
        if source_field["presence"] != field["presence"] or a["kind"] != b["kind"]:
            raise ValueError(f"no approved presence/type conversion for {name}")
        optional = field["presence"] == "bool8"
        body = []
        if optional:
            body.append(f"{new_value}.emplace();")
            access, dest = f"(*{old_value})", f"(*{new_value})"
        else:
            access, dest = old_value, new_value
        if name in constants:
            if (a["kind"] != "scalar" or a["minimum"] != a["maximum"] or a["minimum"] != versions[0] or
                    b["minimum"] != b["maximum"] or b["minimum"] != versions[1]):
                raise ValueError(f"{name}: protocol constant no longer matches the schema")
            body.append(f"{dest} = {literal(b['minimum'])};")
        elif a["kind"] == "struct":
            body.extend(project_fields(a, b, access, dest))
        elif a["kind"] == "enum":
            if (a["values"], a["labels"]) != (b["values"], b["labels"]):
                raise ValueError(f"no approved enum semantics for {name}")
            cpp, _ = scalar(a)
            body.append(f"{dest} = static_cast<std::remove_cvref_t<decltype({dest})>>(static_cast<{cpp}>({access}));")
        elif scalar(a)[0] == scalar(b)[0]:
            body.append(f"{dest} = {access};")
        elif scalar(a)[0].endswith("_t") and scalar(b)[0].endswith("_t"):
            cpp, _ = scalar(b)
            body.extend([f"if (!std::in_range<{cpp}>({access})) return false;", f"{dest} = static_cast<{cpp}>({access});"])
        else:
            raise ValueError(f"no approved scalar conversion for {name}")
        code.extend([f"if ({old_value}) {{", *("    " + line for line in body), "}"] if optional else body)
    return code


def emit_header(source, target, report, protocol_fields):
    header = ["// Generated by MagicStar protocol_codegen; do not edit.", "#pragma once", '#include "wire.h"',
              "#include <optional>", "#include <utility>", "", "namespace magicstar::protocol {"]
    selected = [row for row in report["packets"] if row["reviewed_for_generation"]]
    layouts = {}
    for ir in (source, target):
        version = ir["protocol"]
        header.append(f"namespace v{version} {{")
        for row in selected:
            node = expanded(ir, ir["types"][ir["packets"][row["id"]]["root"]])
            if node["kind"] != "struct" or not complete(node):
                raise ValueError(f"cannot generate {row['name']}")
            layouts[version, row["id"]] = node
            name = row["name"]
            emit_type(name, node, header)
            header.extend([f"inline constexpr std::uint32_t {name}_id = {row['id']};",
                f"inline bool decode(std::string_view body, {name}& output) {{",
                "    if (body.size() > codegen::body_limit) return false;", "    codegen::Reader reader(body);",
                f"    {name} candidate{{}};", "    if (!read_fields(reader, candidate) || !reader.finished()) return false;",
                "    output = std::move(candidate);", "    return true;", "}",
                f"inline bool encode(const {name}& value, std::string& output) {{", "    codegen::Writer writer;",
                "    if (!write_fields(writer, value) || writer.body.size() > codegen::body_limit) return false;",
                "    output.swap(writer.body);", "    return true;", "}", ""])
        header.append(f"}} // namespace v{version}")
    for a, b in ((source["protocol"], target["protocol"]), (target["protocol"], source["protocol"])):
        header.append(f"namespace v{a}_to_v{b} {{")
        for row in selected:
            name, number = row["name"], row["id"]
            fields = project_fields(layouts[a, number], layouts[b, number], "source", "target",
                                    protocol_fields.get(name, ()), (a, b))
            header.extend([f"inline bool project_{name}(std::string_view body, std::string& output) {{",
                f"    v{a}::{name} source{{}};", f"    if (!v{a}::decode(body, source)) return false;",
                f"    v{b}::{name} target{{}};", *("    " + line for line in fields),
                f"    return v{b}::encode(target, output);", "}"])
        header.append(f"}} // namespace v{a}_to_v{b}")
    return "\n".join([*header, "} // namespace magicstar::protocol", ""]), selected


def bytes_literal(text):
    raw = bytes.fromhex(text)
    return 'std::string_view("' + "".join(f"\\x{byte:02x}" for byte in raw) + f'", {len(raw)})'


def emit_tests(source, target, selected, fixtures):
    lines = ['// Generated by MagicStar protocol_codegen; do not edit.', '#include "packets.h"', '#include <iostream>',
             '#include <stdexcept>', 'using namespace magicstar::protocol;',
             'void check(bool pass, const char* test) { if (!pass) throw std::runtime_error(test); }',
             'template <class Packet> void replay(std::string_view body, std::string_view expected,',
             '    bool (*decode)(std::string_view, Packet&), bool (*encode)(const Packet&, std::string&),',
             '    bool (*project)(std::string_view, std::string&)) {',
             '    Packet packet{};', '    std::string output;',
             '    check(decode(body, packet) && encode(packet, output) && output == body, "wire roundtrip");',
             '    check(project(body, output) && output == expected, "cross-version bytes");',
             '    output.assign(body);', '    check(project(output, output) && output == expected, "alias projection");',
             '    output = "sentinel";',
             '    for (std::size_t n = 0; n < body.size(); ++n)',
             '        check(!project(body.substr(0, n), output) && output == "sentinel", "truncated body");',
             '    check(!project(std::string(body) + char(0), output) && output == "sentinel", "trailing byte");',
             '    check(!project(std::string(codegen::body_limit + 1, char(0)), output) && output == "sentinel", "body budget");',
             '    check(encode(packet, output) && output == body, "reader failure must retain value");',
             '    check(!decode(std::string(body) + char(0), packet) && encode(packet, output) && output == body,',
             '          "decoder failure changed output");', '}',
             'int main() try {', '    std::string rejected = "sentinel";']
    count = 0
    for row in selected:
        name = row["name"]
        cases = fixtures[name]
        for a, b in ((source, target), (target, source)):
            x, y = str(a), str(b)
            for case in cases["pairs"]:
                data, expected = bytes_literal(case[x]), bytes_literal(case[y])
                lines.append(f"    replay<v{x}::{name}>({data}, {expected}, v{x}::decode, v{x}::encode, v{x}_to_v{y}::project_{name});")
                count += 1
            for text in cases.get("invalid", {}).get(x, []):
                lines.append(f'    check(!v{x}_to_v{y}::project_{name}({bytes_literal(text)}, rejected) && '
                             f'rejected == "sentinel", "{name} invalid wire or domain");')
                count += 1
    lines.extend([f'    std::cout << "{len(selected)} packets, {count} directed fixture cases passed\\n";',
                  '} catch (const std::exception& error) { std::cerr << error.what() << \'\\n\'; return 1; }', ""])
    return "\n".join(lines), count
