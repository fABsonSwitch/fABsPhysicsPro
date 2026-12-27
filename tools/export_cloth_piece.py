"""Convert one local wearable DAE and optional sibling .rules into private model JSON.

Textures stay with the owner. No files are downloaded, installed or replaced.
"""
import argparse
import json
import math
from pathlib import Path
from xml.etree import ElementTree

FORMAT = "fABsPhysicsPro/cloth-piece-v1"


def check(condition, message="unsupported or malformed wearable geometry"):
    if not condition:
        raise ValueError(message)


def text(path, size):
    check(path.stat().st_size <= size, "file exceeds input limit")
    data = path.read_bytes()
    check(len(data) <= size and b"\0" not in data)
    return data.decode("utf-8-sig")


def rows(values, stride):
    check(1 <= stride <= 16 and len(values) % stride == 0)
    return [values[i:i+stride] for i in range(0, len(values), stride)]


def read_mesh(mesh):
    arrays = {}
    for node in mesh.findall("{*}source"):
        raw = [float(v) for v in node.find("{*}float_array").text.split()]
        check(len(raw) <= 65536 and all(math.isfinite(v) for v in raw))
        stride = int(node.find(".//{*}accessor").get("stride"))
        arrays["#" + node.get("id")] = rows(raw, stride)
    positions = arrays[mesh.find("{*}vertices/{*}input").get("source")]
    check(2 <= len(positions) <= 1536 and all(len(p) == 3 for p in positions))
    points = [v + [1., 1.] for v in positions]
    lines = []
    line = mesh.find("{*}lines")
    if line is not None:
        check(len(line.findall("{*}input")) == 1)
        lines = rows(list(map(int, line.find("{*}p").text.split())), 2)
        check(len(lines) <= 4096 and all(0 <= v < len(points) for edge in lines for v in edge))
    poly = mesh.find("{*}polylist")
    if poly is not None:
        sizes = list(map(int, poly.find("{*}vcount").text.split()))
    else:
        poly = mesh.find("{*}triangles")
        check(poly is not None and 0 < int(poly.get("count")) <= 1536)
        sizes = [3] * int(poly.get("count"))
    check(0 < len(sizes) <= 1536 and all(3 <= n <= 128 for n in sizes))
    inputs = {i.get("semantic"): i for i in poly.findall("{*}input")}
    offsets = {key: int(i.get("offset")) for key, i in inputs.items()}
    check(all(0 <= n < 16 for n in offsets.values()))
    indices = rows(list(map(int, poly.find("{*}p").text.split())), max(offsets.values()) + 1)
    check(sum(sizes) == len(indices))
    uv = arrays[inputs["TEXCOORD"].get("source")]
    colors = arrays[inputs["COLOR"].get("source")]
    offset, faces = 0, []
    for count in sizes:
        face = []
        for index in indices[offset:offset+count]:
            point, tex, color = (index[offsets[key]] for key in ("VERTEX", "TEXCOORD", "COLOR"))
            check(0 <= point < len(points) and 0 <= tex < len(uv) and 0 <= color < len(colors))
            red, green = colors[color][:2]
            check(0 <= red <= 1 and 0 <= green <= 1)
            points[point][3:] = [red, green]
            face.append([point, *uv[tex][:2]])
        # VerletSimulation.addCloth advances past polygons with other counts.
        if count in (3, 4):
            faces.append(face)
        offset += count
    check(faces)
    return {"nodes": points, "faces": faces, "lines": lines}


def derive(source):
    source = Path(source)
    check(source.suffix.lower() == ".dae", "expected a local .dae input")
    xml = text(source, 4*1024*1024)
    check("<!DOCTYPE" not in xml and "<!ENTITY" not in xml, "external XML declarations unsupported")
    root = ElementTree.fromstring(xml)
    result = {"format": FORMAT, "name": source.stem, "rules": {}}
    rules = source.with_suffix(".rules")
    if rules.exists():
        result["rules"] = json.loads(text(rules, 65536))
        check(isinstance(result["rules"], dict))
    for geometry in root.findall("{*}library_geometries/{*}geometry"):
        name = "player" if geometry.get("name") == "Player" else "cloth"
        check(name not in result, "ambiguous wearable meshes")
        result[name] = read_mesh(geometry.find("{*}mesh"))
    check("cloth" in result)
    return result


def export(source, destination):
    output = Path(destination)
    check(output.suffix.lower() == ".json", "destination must be a new .json file")
    result = derive(source)
    payload = json.dumps(result, separators=(",", ":"), allow_nan=False)
    with output.open("x", encoding="utf-8", newline="\n") as stream:
        stream.write(payload + "\n")
    return len(result["cloth"]["faces"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        count = export(args.source, args.destination)
    except (OSError, ValueError, KeyError, AttributeError, ElementTree.ParseError, TypeError, RecursionError) as error:
        parser.error(str(error) or "unsupported input")
    print(f"Read {count} cloth faces. Use the original companion texture. Keep the result private.")
