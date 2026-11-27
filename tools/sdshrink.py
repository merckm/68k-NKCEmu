#!/usr/bin/env python3
"""
Shrink a JADOS SD card image (NKC Tang Nano FPGA SoC) for the emulator.

JADOS divides the card into up to 26 drives A..Z. Each drive starts with a track table
(256 entries of 4 bytes, E5E5E5E5 = free track, entry 0 = track 0 with the table and the
directory) followed by the directory (32 byte entries). Everything behind the last drive
is not used by JADOS.

The tool
  * finds the drives by their track tables,
  * cuts the image behind the last (or the last selected) drive,
  * optionally fills the free tracks with zeros (--clean), so the image can be stored
    as sparse file or compressed well,
  * writes the result as sparse file, or compressed if the output ends with .gz/.xz/.zip.

The size is chosen so that the GP sees all drives: the GP calculates the card size as
C_SIZE * 1024 blocks (instead of (C_SIZE + 1) * 1024), the emulator reports
C_SIZE = blocks / 1024 - 1. So the image needs one more 512 KB unit behind the last drive.

Usage:
  sdshrink.py info  <image>
  sdshrink.py shrink <image> <output> [--clean] [--drives A-F] [--force]

The input may be a raw image or a .zip/.gz/.xz archive with the image.
"""

import argparse
import gzip
import lzma
import mmap
import os
import shutil
import sys
import tempfile
import zipfile

BLOCK = 512
UNIT = 1024                     # card size unit of the CSD (C_SIZE) in blocks = 512 KB
TRACKS = 256                    # entries of a track table
FREE = b"\xe5\xe5\xe5\xe5"
DIR_ENTRY = 32
DEFAULT_TRACK_BLOCKS = 20       # 10 KB tracks (1 GB card: 2.5 MB drives)


class Drive(object):
    def __init__(self, letter, start, blocks):
        self.letter = letter
        self.start = start          # first block
        self.blocks = blocks        # size in blocks
        self.track_blocks = blocks // TRACKS
        self.free_tracks = []       # tracks >= 1 marked free
        self.files = []             # (name, start track)
        self.errors = []


def valid_table(data):
    """Track table: entry 0 free (reserved), others free or two words < 256 or 0xFFFF."""
    if len(data) < TRACKS * 4 or data[0:4] != FREE:
        return False
    for k in range(1, TRACKS):
        e = data[k * 4:k * 4 + 4]
        if e == FREE:
            continue
        for w in (int.from_bytes(e[0:2], "big"), int.from_bytes(e[2:4], "big")):
            if w != 0xFFFF and w >= TRACKS:
                return False
    return True


def find_drives(img):
    """Returns the list of drives (start block, size) found by their track tables."""
    nblocks = len(img) // BLOCK
    cand = []
    pos = img.find(FREE, 0)
    while pos != -1:
        if pos % BLOCK == 0:
            b = pos // BLOCK
            if valid_table(img[pos:pos + TRACKS * 4]):
                cand.append(b)
            pos = img.find(FREE, (b + 1) * BLOCK)
        else:
            pos = img.find(FREE, (pos // BLOCK + 1) * BLOCK)
    candset = set(cand)
    best = []
    for i, c0 in enumerate(cand):
        for c1 in cand[i + 1:i + 40]:
            stride = c1 - c0
            if stride % TRACKS != 0:
                continue
            chain = [c0]
            while chain[-1] + stride in candset and len(chain) < 26:
                chain.append(chain[-1] + stride)
            if len(chain) > len(best):
                best = [(c, stride) for c in chain]
        if len(best) >= 2:
            break
    if not best and cand:
        best = [(cand[0], DEFAULT_TRACK_BLOCKS * TRACKS)]
    drives = []
    for i, (start, stride) in enumerate(best):
        if start + stride > nblocks:
            stride = nblocks - start
        drives.append(Drive(chr(ord("A") + i), start, stride))
    return drives


def analyse(img, drive):
    base = drive.start * BLOCK
    table = img[base:base + TRACKS * 4]
    used = set()
    for k in range(1, TRACKS):
        if table[k * 4:k * 4 + 4] == FREE:
            drive.free_tracks.append(k)
        else:
            used.add(k)
    # directory: rest of track 0 behind the 1 KB table
    for off in range(1024, drive.track_blocks * BLOCK, DIR_ENTRY):
        e = img[base + off:base + off + DIR_ENTRY]
        if e[0:2] != b"\x00\x00" or e[2] in (0x00, 0xE5):
            continue
        name = e[2:10].decode("latin-1").strip()
        ext = e[12:15].decode("latin-1").strip()
        track = int.from_bytes(e[16:18], "big")
        fname = name + "." + ext if ext else name
        drive.files.append((fname, track))
        if track == 0 or track >= TRACKS or track not in used:
            drive.errors.append("%s: start track %d is not allocated" % (fname, track))


def target_blocks(end):
    """Smallest image size (multiple of 512 KB) with C_SIZE * 1024 >= end."""
    units = (end + UNIT - 1) // UNIT
    if (units - 1) * UNIT < end:
        units += 1
    return units * UNIT


def parse_drives(spec):
    spec = spec.upper().replace(" ", "")
    if "-" in spec:
        a, b = spec.split("-", 1)
    else:
        a, b = "A", spec
    if len(a) != 1 or len(b) != 1 or a != "A" or not ("A" <= b <= "Z"):
        raise argparse.ArgumentTypeError("drives must be A-<letter>, e.g. A-F")
    return ord(b) - ord("A") + 1


def open_image(path):
    """Returns (bytes-like image, cleanup). Archives are extracted to a temporary file."""
    lower = path.lower()
    tmp = None
    if lower.endswith((".zip", ".gz", ".xz")):
        tmp = tempfile.NamedTemporaryFile(prefix="sdshrink_", suffix=".img", delete=False)
        if lower.endswith(".zip"):
            with zipfile.ZipFile(path) as z:
                names = [n for n in z.namelist() if not n.endswith("/")]
                if len(names) != 1:
                    sys.exit("error: %s must contain exactly one image" % path)
                with z.open(names[0]) as src:
                    shutil.copyfileobj(src, tmp, 1 << 20)
        else:
            opener = gzip.open if lower.endswith(".gz") else lzma.open
            with opener(path, "rb") as src:
                shutil.copyfileobj(src, tmp, 1 << 20)
        tmp.close()
        path = tmp.name
    f = open(path, "rb")
    img = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

    def cleanup():
        img.close()
        f.close()
        if tmp is not None:
            os.unlink(tmp.name)
    return img, cleanup


def write_output(path, chunks, size):
    """Writes the chunks; raw images as sparse file (zero chunks are skipped)."""
    lower = path.lower()
    if lower.endswith(".zip"):
        name = os.path.basename(path)[:-4]
        if not name.lower().endswith(".img"):
            name += ".img"
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
            with z.open(name, "w", force_zip64=True) as dst:
                for c in chunks:
                    dst.write(c)
        return
    if lower.endswith((".gz", ".xz")):
        opener = gzip.open if lower.endswith(".gz") else lzma.open
        with opener(path, "wb") as dst:
            for c in chunks:
                dst.write(c)
        return
    with open(path, "wb") as dst:
        for c in chunks:
            if c.count(0) == len(c):
                dst.seek(len(c), os.SEEK_CUR)
            else:
                dst.write(c)
        dst.truncate(size)


def report(drives, nblocks):
    print("image: %d blocks (%.1f MB)" % (nblocks, nblocks * BLOCK / 1048576.0))
    if not drives:
        print("no JADOS drives found")
        return
    d0 = drives[0]
    print("drives: %d, first at block %d, %d blocks (%.1f MB) each, track %d KB"
          % (len(drives), d0.start, d0.blocks, d0.blocks * BLOCK / 1048576.0,
             d0.track_blocks * BLOCK // 1024))
    print("drive  files  used tracks  free tracks")
    for d in drives:
        print("  %s    %5d  %11d  %11d" % (d.letter, len(d.files),
                                          TRACKS - 1 - len(d.free_tracks), len(d.free_tracks)))
        for e in d.errors:
            print("       warning: %s" % e)
    end = drives[-1].start + drives[-1].blocks
    t = target_blocks(end)
    print("end of drive %s: block %d, shrunk size: %d blocks = %d bytes (%.1f MB)"
          % (drives[-1].letter, end, t, t * BLOCK, t * BLOCK / 1048576.0))


def cmd_info(args):
    img, cleanup = open_image(args.image)
    try:
        drives = find_drives(img)
        for d in drives:
            analyse(img, d)
        report(drives, len(img) // BLOCK)
    finally:
        cleanup()
    return 0


def cmd_shrink(args):
    if os.path.exists(args.output) and os.path.samefile(args.image, args.output):
        sys.exit("error: input and output must be different files")
    img, cleanup = open_image(args.image)
    try:
        nblocks = len(img) // BLOCK
        drives = find_drives(img)
        if not drives:
            sys.exit("error: no JADOS drives found in %s" % args.image)
        for d in drives:
            analyse(img, d)
        keep = drives
        if args.drives:
            keep = drives[:args.drives]
            dropped = [d for d in drives[args.drives:] if d.files or len(d.free_tracks) < TRACKS - 1]
            if dropped and not args.force:
                sys.exit("error: drives %s contain files, use --force to drop them"
                         % ",".join(d.letter for d in dropped))
        errors = [e for d in keep for e in d.errors]
        if errors and args.clean and not args.force:
            for e in errors:
                print("warning: " + e)
            sys.exit("error: inconsistent directory, --clean refused (use --force)")

        end = keep[-1].start + keep[-1].blocks
        size_blocks = target_blocks(end)
        size = size_blocks * BLOCK
        if size_blocks > nblocks:
            print("note: the image is smaller than the shrunk size, it is padded with zeros")

        zero_ranges = []        # byte ranges of free tracks
        if args.clean:
            for d in keep:
                tb = d.track_blocks * BLOCK
                for k in d.free_tracks:
                    s = d.start * BLOCK + k * tb
                    zero_ranges.append((s, s + tb))
        # the area behind the last drive is not used
        zero_ranges.append((end * BLOCK, size))
        zero_ranges.sort()

        def chunks():
            pos = 0
            zi = 0
            step = 1 << 16
            while pos < size:
                n = min(step, size - pos)
                buf = bytearray(img[pos:min(pos + n, len(img))])
                buf.extend(bytes(n - len(buf)))
                while zi < len(zero_ranges) and zero_ranges[zi][1] <= pos:
                    zi += 1
                k = zi
                while k < len(zero_ranges) and zero_ranges[k][0] < pos + n:
                    a = max(zero_ranges[k][0], pos) - pos
                    b = min(zero_ranges[k][1], pos + n) - pos
                    buf[a:b] = bytes(b - a)
                    k += 1
                yield bytes(buf)
                pos += n

        write_output(args.output, chunks(), size)
        cleared = sum(len(d.free_tracks) for d in keep) if args.clean else 0
        print("%s: drives A-%s, %d blocks (%.1f MB)%s"
              % (args.output, keep[-1].letter, size_blocks, size / 1048576.0,
                 ", %d free tracks cleared" % cleared if args.clean else ""))
    finally:
        cleanup()
    return 0


def main(argv=None):
    p = argparse.ArgumentParser(description="Shrink a JADOS SD card image for the NKC emulator.")
    sub = p.add_subparsers(dest="cmd")
    pi = sub.add_parser("info", help="show the JADOS drives of an image")
    pi.add_argument("image")
    ps = sub.add_parser("shrink", help="write a shrunk image")
    ps.add_argument("image")
    ps.add_argument("output", help="raw image (written sparse) or .gz/.xz/.zip")
    ps.add_argument("--clean", action="store_true", help="fill free tracks with zeros")
    ps.add_argument("--drives", type=parse_drives, metavar="A-X",
                    help="keep only the drives A..X (JADOS reports the others as invalid)")
    ps.add_argument("--force", action="store_true",
                    help="drop drives with files / clean despite directory warnings")
    args = p.parse_args(argv)
    if args.cmd == "info":
        return cmd_info(args)
    if args.cmd == "shrink":
        return cmd_shrink(args)
    p.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())
