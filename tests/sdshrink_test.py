#!/usr/bin/env python3
"""Test of tools/sdshrink.py with a synthetic JADOS SD card image."""
import os
import random
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "sdshrink.py")
BLOCK = 512
FIRST = 100                 # first drive
TRACK = 4                   # blocks per track -> drive = 1024 blocks
DRIVE = 256 * TRACK
FREE = b"\xe5" * 4
failures = 0


def check(cond, msg):
    global failures
    if not cond:
        failures += 1
        print("FAIL: " + msg)


def make_image(path, consistent=True):
    rnd = random.Random(1)
    img = bytearray(rnd.getrandbits(8) for _ in range((FIRST + 3 * DRIVE + 3000) * BLOCK))
    for d in range(3):
        base = (FIRST + d * DRIVE) * BLOCK
        table = bytearray(FREE * 256)
        img[base + 1024:base + TRACK * BLOCK] = b"\xe5" * (TRACK * BLOCK - 1024)
        if d == 0:          # file on tracks 1, 2 (linked), start track 1 (or a free one)
            table[4:8] = b"\xff\xff\x00\x02"
            table[8:12] = b"\x00\x01\xff\xff"
            entry = b"\x00\x00" + b"TEST    " + b"\x00\x00" + b"TXT\x00" + \
                (1 if consistent else 5).to_bytes(2, "big") + b"\x00\x02" + bytes(12)
            img[base + 1024:base + 1024 + 32] = entry
        img[base:base + 1024] = table
    with open(path, "wb") as f:
        f.write(img)
    return img


def run(*args):
    p = subprocess.run([sys.executable, TOOL] + list(args), stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, universal_newlines=True)
    return p.returncode, p.stdout


def main():
    tmp = tempfile.mkdtemp(prefix="sdshrink_test_")
    src = os.path.join(tmp, "card.img")
    out = os.path.join(tmp, "out.img")
    img = make_image(src)

    rc, txt = run("info", src)
    check(rc == 0 and "drives: 3, first at block 100" in txt, "info: " + txt)

    # end of C = 100 + 3 * 1024 = 3172 -> 4 units, GP sees 3 * 1024 < 3172 -> 5 units
    rc, txt = run("shrink", src, out, "--clean")
    check(rc == 0, "shrink --clean: " + txt)
    res = open(out, "rb").read()
    check(len(res) == 5 * 1024 * BLOCK, "size %d" % len(res))
    a = FIRST * BLOCK
    t = TRACK * BLOCK
    check(res[:a] == img[:a], "boot area kept")
    check(res[a:a + 3 * t] == img[a:a + 3 * t], "track 0..2 of drive A kept")
    check(res[a + 3 * t:a + 256 * t].count(0) == 253 * t, "free tracks of A cleared")
    end = (FIRST + 3 * DRIVE) * BLOCK
    check(res[end:].count(0) == len(res) - end, "area behind drive C is zero")

    rc, txt = run("shrink", src, out)
    res = open(out, "rb").read()
    check(rc == 0 and res[:end] == img[:end], "without --clean the drives are unchanged")

    # end of B = 2148 -> 3 units, GP sees 2 * 1024 < 2148 -> 4 units
    rc, txt = run("shrink", src, out, "--drives", "A-B")
    check(rc == 0 and len(open(out, "rb").read()) == 4 * 1024 * BLOCK, "drives A-B: " + txt)
    rc, txt = run("shrink", src, out, "--drives", "A-Z")
    check(rc == 0 and len(open(out, "rb").read()) == 5 * 1024 * BLOCK, "drives A-Z: " + txt)

    xz = os.path.join(tmp, "out.img.xz")
    run("shrink", src, out, "--clean")
    rc, txt = run("shrink", out, xz)
    out2 = os.path.join(tmp, "out2.img")
    rc2, txt2 = run("shrink", xz, out2)
    check(rc == 0 and rc2 == 0 and open(out, "rb").read() == open(out2, "rb").read(),
          "xz round trip")

    # files on a dropped drive / inconsistent directory
    img2 = bytearray(img)
    base = (FIRST + 2 * DRIVE) * BLOCK
    img2[base + 4:base + 8] = b"\xff\xff\xff\xff"
    open(src, "wb").write(img2)
    rc, txt = run("shrink", src, out, "--drives", "A-B")
    check(rc != 0 and "drives C contain files" in txt, "drop C refused: " + txt)
    rc, txt = run("shrink", src, out, "--drives", "A-B", "--force")
    check(rc == 0, "drop C forced: " + txt)
    make_image(src, consistent=False)
    rc, txt = run("shrink", src, out, "--clean")
    check(rc != 0 and "not allocated" in txt, "inconsistent directory: " + txt)
    rc, txt = run("shrink", src, out, src)
    check(rc != 0, "usage error")
    rc, txt = run("shrink", src, src)
    check(rc != 0 and "different" in txt, "same file refused")

    for f in os.listdir(tmp):
        os.unlink(os.path.join(tmp, f))
    os.rmdir(tmp)
    print("sdshrink_test: %s (%d failures)" % ("FAIL" if failures else "PASS", failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
