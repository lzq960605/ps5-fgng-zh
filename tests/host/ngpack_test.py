#!/usr/bin/env python3
"""ngpack_test.py - tools/ngpack.py against tests/host/graph_test.c.
SPDX-License-Identifier: GPL-3.0-or-later

    ngpack_test.py <graph_test binary> <work folder>

The made-up pack of graph_test.c is written here a second time, as a text and two shader files; the pack ngpack.py
makes from them must be the same bytes as the one graph_test builds by hand (graph_test --write), graph_test must
accept it, and texts with a mistake must be refused.
"""
import os
import struct
import subprocess
import sys

test, work = sys.argv[1], sys.argv[2]
tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "ngpack.py")
os.makedirs(work, exist_ok=True)


def shader(wave, group, user_words, table_word, table_bytes, bindings, code):
    head = struct.pack("<16I", 0x3153474E, 96, 16, wave, group, group, 1, 0x602C0001, 0x00000986, 0, user_words,
                       table_word, table_bytes, 2, len(bindings), 0)
    body = b"".join(struct.pack("<BBHI", *b) for b in bindings)
    return (head + body).ljust(96, b"\0") + struct.pack("<4I", *code)


open(f"{work}/a.ngs", "wb").write(shader(32, 8, 3, 2, 96, [(0, 1, 16, 0), (1, 2, 48, 16), (2, 4, 32, 64)],
                                         [0xA0A0A0A0, 0xA1A1A1A1, 0xA2A2A2A2, 0xA3A3A3A3]))
open(f"{work}/b.ngs", "wb").write(shader(64, 16, 1, 0, 128, [(1, 2, 48, 0), (2, 2, 48, 48), (3, 4, 32, 96)],
                                         [0xB0B0B0B0, 0xB1B1B1B1, 0xB2B2B2B2, 0xB3B3B3B3]))
BLOCK = bytes(list(range(1, 21)) + [0x77] * 4 + list(range(25, 33))).hex()
TEXT = f"""ngpack 1            # the pack of tests/host/graph_test.c
frame 64 36
states 2
block {BLOCK} phase 20
image a rgba8 64 36 work
image b rgba8 64 36 work
image c r16f 16 9 work
image d r8 300 2 work
image newer rgba8 64 36 newer
image added rgba8 64 36 added
image older rgba8 64 36 older
image scratch rgba8 64 36 scratch
shader A a.ngs
shader B b.ngs
list real 0
pass A 8 5
bind 2 write a
bind 0 block
bind 1 read newer clamp linear
pass B 1 1
bind 0 block
bind 1 read a zero linear
bind 2 read b clamp nearest
bind 3 write c
pass A 38 1
bind 0 block
bind 1 read b clamp linear
bind 2 write d
pass B 4 3
bind 1 read older clamp linear
bind 2 read newer clamp linear
bind 3 write scratch
list real 1
pass A 8 5
bind 0 block
bind 1 read newer clamp linear
bind 2 write b
pass B 1 1
bind 1 read b zero linear
bind 2 read a clamp nearest
bind 3 write c
pass A 38 1
bind 0 block
bind 1 read a clamp linear
bind 2 write d
pass B 4 3
bind 1 read older clamp linear
bind 2 read newer clamp linear
bind 3 write scratch
list added 0
pass A 8 5
bind 0 block
bind 1 read c zero linear
bind 2 write added
list added 1
pass A 8 5
bind 0 block
bind 1 read d zero linear
bind 2 write added
end
"""
fails = 0


def expect(cond, what):
    global fails
    if not cond:
        print("FAIL ngpack_test: " + what)
        fails += 1


def run(text, name):
    open(f"{work}/{name}.txt", "w", encoding="utf-8").write(text)
    return subprocess.run([sys.executable, tool, f"{work}/{name}.txt", work, f"{work}/{name}.ngp"], capture_output=True, text=True)


r = run(TEXT, "good")
expect(r.returncode == 0, "the good text is refused: " + r.stderr)
subprocess.run([test, "--write", f"{work}/hand.ngp"], check=True)
expect(open(f"{work}/good.ngp", "rb").read() == open(f"{work}/hand.ngp", "rb").read(), "the pack differs from graph_test's own")
r = subprocess.run([test, f"{work}/good.ngp"], capture_output=True, text=True)
want = ("pack ok: frame 64x36, states 2, images 8 (work 4, 21760 bytes), shaders 2, passes 10, binds 31, block 32\n"
        "state 0: a frame 4 dispatches (2 barriers), an added frame 1 (1 barriers); tables that change 6\n"
        "memory with 3 added frames, 4 places, images at multiples of 65536: fixed 5632, images 262144 bytes\n")
expect(r.returncode == 0 and r.stdout == want, "graph_test on the pack says: " + r.stdout + r.stderr)

for change, why in [(("image c r16f", "image c r17f"), "an unknown format"),
                    (("bind 3 write c", "bind 3 write e"), "an unknown image"),
                    (("pass B 1 1", "pass C 1 1"), "an unknown shader"),
                    (("read newer clamp linear", "read newer clamp"), "a short bind line"),
                    (("image b rgba8 64 36 work", "image a rgba8 64 36 work"), "an image name twice"),
                    (("\nend\n", "\n"), "no end line"),
                    (("states 2", "state 2"), "an unknown statement")]:
    expect(TEXT.count(change[0]) >= 1, "test text lacks " + change[0])
    r = run(TEXT.replace(change[0], change[1], 1), "bad")
    expect(r.returncode != 0 and r.stderr.startswith("ngpack: "), why + " is not refused")
# a text ngpack.py takes but the check does not: the added frame read
r = run(TEXT.replace("bind 1 read c zero linear", "bind 1 read added zero linear", 1), "role")
expect(r.returncode == 0, "the role text is refused by the tool")
r = subprocess.run([test, f"{work}/role.ngp"], capture_output=True, text=True)
expect(r.returncode != 0 and "pack refused: -19" in r.stdout, "a read of the added frame passes the check: " + r.stdout)

if fails:
    sys.exit(1)
print("ok ngpack_test")
