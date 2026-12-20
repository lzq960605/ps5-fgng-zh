#!/usr/bin/env python3
"""ngpack.py - writes a graph pack (common/ng_pack.h) from a text and a folder of .ngs shader files.
SPDX-License-Identifier: GPL-3.0-or-later

    ngpack.py <graph.txt> <shader folder> <out.ngp>

The text, one statement a line, '#' starts a comment:

    ngpack 1
    frame <width> <height>
    states <count>
    block <hex bytes> [phase <offset>]          the settings block, and where the added frame's phase goes (a float)
    image <name> <format> <width> <height> <role>
                                                format: rgba8 r8 rgba16f rg16f r16f; role: work newer added older scratch
    shader <name> <file>                        a .ngs file of the shader folder
    list real|added <state>                     the passes that follow belong to it; one of each for every state
    pass <shader name> <groups x> <groups y>
    bind <number> block
    bind <number> read <image name> clamp|zero linear|nearest
    bind <number> write <image name>
    end

The tool knows the file's shape only. gpu/ng_graph.c checks a pack fully before it is used (and tests/host/graph_test
<pack> does the same on the PC); here only what a text can get wrong is refused.
"""
import struct
import sys

MAGIC = 0x3150474E
NONE = 0xFFFFFFFF
FORMATS = {"rgba8": 0, "r8": 1, "rgba16f": 2, "rg16f": 3, "r16f": 4}
ROLES = {"work": 0, "newer": 1, "added": 2, "older": 3, "scratch": 4}
KINDS = {"real": 0, "added": 1}


def die(what):
    sys.exit("ngpack: " + what)


def sum32(data):
    s = 2166136261
    for i, b in enumerate(data):
        s = ((s ^ (0 if 12 <= i < 16 else b)) * 16777619) & 0xFFFFFFFF
    return s


def parse(path):
    g = {"frame": None, "states": None, "block": b"", "phase": NONE, "images": [], "shaders": [], "lists": []}
    image_at, shader_at = {}, {}
    ended = False
    for number, raw in enumerate(open(path, encoding="utf-8"), 1):
        words = raw.split("#", 1)[0].split()
        if not words:
            continue
        here = f"{path}:{number}: "
        if ended:
            die(here + "text after end")
        key, args = words[0], words[1:]
        try:
            if key == "ngpack":
                if args != ["1"]:
                    die(here + "not a version 1 text")
            elif key == "frame":
                g["frame"] = (int(args[0]), int(args[1]))
            elif key == "states":
                g["states"] = int(args[0])
            elif key == "block":
                g["block"] = bytes.fromhex(args[0])
                if len(args) == 3 and args[1] == "phase":
                    g["phase"] = int(args[2])
                elif len(args) != 1:
                    die(here + "block <hex> [phase <offset>]")
            elif key == "image":
                name, fmt, w, h, role = args
                if name in image_at:
                    die(here + f"image {name} twice")
                image_at[name] = len(g["images"])
                g["images"].append((int(w), int(h), FORMATS[fmt], ROLES[role]))
            elif key == "shader":
                name, file = args
                if name in shader_at:
                    die(here + f"shader {name} twice")
                shader_at[name] = len(g["shaders"])
                g["shaders"].append(file)
            elif key == "list":
                g["lists"].append({"kind": KINDS[args[0]], "state": int(args[1]), "passes": []})
            elif key == "pass":
                g["lists"][-1]["passes"].append({"shader": shader_at[args[0]], "gx": int(args[1]), "gy": int(args[2]), "binds": []})
            elif key == "bind":
                binds = g["lists"][-1]["passes"][-1]["binds"]
                n = int(args[0])
                if args[1] == "block" and len(args) == 2:
                    binds.append((n, 0, 0, 0, 0))
                elif args[1] == "read" and len(args) == 5:
                    binds.append((n, 1, {"clamp": 0, "zero": 1}[args[3]], {"linear": 0, "nearest": 1}[args[4]], image_at[args[2]]))
                elif args[1] == "write" and len(args) == 3:
                    binds.append((n, 2, 0, 0, image_at[args[2]]))
                else:
                    die(here + "bind <number> block | read <image> clamp|zero linear|nearest | write <image>")
            elif key == "end":
                ended = True
            else:
                die(here + f"unknown statement {key}")
        except (KeyError, IndexError, ValueError) as e:
            die(here + f"cannot read this line ({type(e).__name__}: {e})")
    if not ended:
        die(f"{path}: no end line (a cut file?)")
    if g["frame"] is None or g["states"] is None:
        die(f"{path}: frame and states are needed")
    for l in g["lists"]:
        for p in l["passes"]:
            p["binds"].sort()
    return g


def build(g, shader_dir):
    out = bytearray(96)

    def append(data, align):
        while len(out) % align:
            out.append(0)
        at = len(out)
        out.extend(data)
        return at

    images_at = append(b"".join(struct.pack("<HHBBH", w, h, f, r, 0) for w, h, f, r in g["images"]), 4)
    places = []
    for file in g["shaders"]:
        data = open(f"{shader_dir}/{file}", "rb").read()
        places.append((append(data, 16), len(data)))
    shaders_at = append(b"".join(struct.pack("<II", at, n) for at, n in places), 4)
    lists, passes, binds = bytearray(), bytearray(), bytearray()
    pass_count = bind_count = 0
    for l in g["lists"]:
        lists += struct.pack("<BBHII", l["kind"], l["state"], 0, pass_count, len(l["passes"]))
        for p in l["passes"]:
            passes += struct.pack("<HHHHI", p["shader"], p["gx"], p["gy"], len(p["binds"]), bind_count)
            for n, kind, edge, nearest, image in p["binds"]:
                binds += struct.pack("<BBBBHH", n, kind, edge, nearest, image, 0)
            bind_count += len(p["binds"])
        pass_count += len(l["passes"])
    lists_at = append(lists, 4)
    passes_at = append(passes, 4)
    binds_at = append(binds, 4)
    block_at = append(g["block"], 4) if g["block"] else 0
    header = struct.pack("<24I", MAGIC, 96, len(out), 0, g["frame"][0], g["frame"][1], g["states"],
                         len(g["images"]), images_at, len(g["shaders"]), shaders_at, len(g["lists"]), lists_at,
                         pass_count, passes_at, bind_count, binds_at, len(g["block"]), block_at, g["phase"], 0, 0, 0, 0)
    out[0:96] = header
    out[12:16] = struct.pack("<I", sum32(out))
    return bytes(out)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    data = build(parse(sys.argv[1]), sys.argv[2])
    with open(sys.argv[3], "wb") as f:
        f.write(data)
    print(f"ngpack: {sys.argv[3]}: {len(data)} bytes")


if __name__ == "__main__":
    main()
