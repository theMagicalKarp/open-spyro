"""Data images from asm: the main EXE's and each overlay's data bytes.

Every byte the game reads as data at a PS1 address (main ``.rodata`` before
``.text`` and ``.data``; each overlay's leading ``.rodata`` and trailing
``.data``) comes from committed asm under ``asm/**/data/``. Those files use only
``.word``/``.short``/``.byte``/``.asciz`` and ``.align 2``, so this converts
them to bytes without a MIPS assembler:

* sections are laid out in file order from the segment's file offset, each
  starting word-aligned;
* ``.word sym`` resolves through the segment's own data labels, its ``text.s``
  labels (``.L`` jump-table targets and functions, by the vram of the next
  instruction), its overlay symbol files, then the main symbol files;
* ``.ifndef HAVE_C_*`` guards are ignored: a C owner emits the same bytes.

``write_c`` emits the generated C the native host builds in (see
``src/native/host/data_image.h``); ``check_build`` compares each range with the
matching build's ``build/main/SCUS_942.28`` and ``build/overlays/*.ovl``.
"""

from __future__ import annotations

import json
import re
import struct
from dataclasses import dataclass, field
from pathlib import Path

from open_spyro.gen_syms_ld import read_symbols
from open_spyro.native import MAIN_SYMBOL_FILES
from open_spyro.paths import repo_root

# The main EXE: PS-X EXE file offset 0x800 loads at 0x80010000.
MAIN_VRAM = 0x80010000
MAIN_FILE_OFF = 0x800
MAIN_END_OFF = 0x66000  # end of .data (.bss is not in the file)
MAIN_TEXT_OFF = 0x2A04
MAIN_DATA_OFF = 0x5C3E0

# `/* off vram [bytes] */ .directive args`
_LINE = re.compile(
    r"^\s*/\*\s*([0-9A-F]+)\s+([0-9A-F]{8})(?:\s+([0-9A-F]+))?\s*\*/\s*(\.\w+)\s+(.*)$"
)
# The `/* hex */` line spimdisasm writes under an `.asciz`.
_BYTES_COMMENT = re.compile(r"^\s*/\*\s*([0-9A-F]+)\s*\*/\s*$")
_DLABEL = re.compile(r"^\s*dlabel\s+(\w+)\s*$")
_TEXT_LABEL = re.compile(r"^\s*(?:[gja]label\s+([\w.]+)|(\.L[0-9A-Fa-f]+):)\s*$")
_TEXT_INSN = re.compile(r"^\s*/\*\s*[0-9A-F]+\s+([0-9A-F]{8})\s+[0-9A-F]{8}\s*\*/")
_IGNORED = re.compile(
    r"^\s*(?:$|\.include\b|\.section\b|\.ifndef\b|\.endif\b|nonmatching\b|enddlabel\b|/\*.*\*/\s*$)"
)

_ESCAPES = {"n": 10, "t": 9, "r": 13, "f": 12, "v": 11, "b": 8, "a": 7, "\\": 92, '"': 34}


@dataclass
class Item:
    """One data directive, placed at ``off`` (file offset in the segment)."""

    path: Path
    lineno: int
    off: int
    directive: str
    arg: str
    size: int
    comment_off: int | None = None
    comment_vram: int | None = None
    comment_bytes: bytes | None = None


@dataclass
class Range:
    off: int  # file offset in the segment image
    vram: int
    data: bytearray = field(default_factory=bytearray)


@dataclass
class Segment:
    """Main or one overlay: its data asm files and where they sit."""

    name: str
    vram: int  # vram of file offset 0 (main: of MAIN_FILE_OFF)
    base_off: int  # file offset that loads at ``vram``
    size: int  # image size from ``base_off`` (to the end of the file)
    wad_slot: int  # -1 for main
    text_off: int  # file offset of .text (the end of the leading .rodata)
    parts: list[tuple[Path, int]]  # (asm file, file offset it starts at)
    text: Path
    sym_files: list[Path]


def unescape(s: str) -> bytes:
    """A GNU as string literal body (no quotes) -> bytes."""
    out = bytearray()
    i = 0
    while i < len(s):
        c = s[i]
        if c != "\\":
            out += c.encode("latin-1")
            i += 1
            continue
        i += 1
        e = s[i]
        if e == "x":
            j = i + 1
            while j < len(s) and s[j] in "0123456789abcdefABCDEF":
                j += 1
            out.append(int(s[i + 1 : j], 16) & 0xFF)
            i = j
        elif e in "01234567":
            j = i
            while j < len(s) and j < i + 3 and s[j] in "01234567":
                j += 1
            out.append(int(s[i:j], 8) & 0xFF)
            i = j
        elif e in _ESCAPES:
            out.append(_ESCAPES[e])
            i += 1
        else:  # GNU as keeps an unknown escape's character
            out += e.encode("latin-1")
            i += 1
    return bytes(out)


def _asciz_arg(arg: str) -> bytes:
    m = re.fullmatch(r'"((?:[^"\\]|\\.)*)"\s*', arg)
    if not m:
        raise ValueError(f"bad .asciz operand: {arg}")
    return unescape(m.group(1)) + b"\0"


def parse_file(path: Path, start: int) -> tuple[list[Item], dict[str, int], int]:
    """Lay out one data asm file from file offset ``start``.

    Returns its items, its ``dlabel`` offsets and the offset it ends at."""
    items: list[Item] = []
    labels: dict[str, int] = {}
    off = start
    lines = path.read_text().splitlines()
    for n, line in enumerate(lines, 1):
        m = _LINE.match(line)
        if m:
            c_off, c_vram, c_bytes, directive, arg = m.groups()
            arg = arg.strip()
            if directive == ".word":
                size = 4
            elif directive == ".short":
                size = 2
            elif directive == ".byte":
                size = 1
            elif directive == ".asciz":
                size = len(_asciz_arg(arg))
                nxt = _BYTES_COMMENT.match(lines[n]) if n < len(lines) else None
                c_bytes = nxt.group(1) if nxt else None
            else:
                raise SystemExit(f"{path}:{n}: unsupported directive {directive}")
            items.append(
                Item(
                    path,
                    n,
                    off,
                    directive,
                    arg,
                    size,
                    int(c_off, 16),
                    int(c_vram, 16),
                    bytes.fromhex(c_bytes) if c_bytes else None,
                )
            )
            off += size
            continue
        m = _DLABEL.match(line)
        if m:
            labels[m.group(1)] = off
            continue
        # Every section starts on a word (the rodata slot scripts pin them
        # there), even one without a trailing `.align 2`.
        if line.strip() == ".align 2" or line.startswith(".section"):
            off = (off + 3) & ~3
            continue
        if _IGNORED.match(line):
            continue
        raise SystemExit(f"{path}:{n}: unsupported line: {line.strip()}")
    return items, labels, off


def text_labels(path: Path) -> dict[str, int]:
    """Label (``.L`` jump-table target or function) -> vram of the instruction
    that follows it in ``text.s``."""
    out: dict[str, int] = {}
    pending: list[str] = []
    for line in path.read_text().splitlines():
        m = _TEXT_LABEL.match(line)
        if m:
            pending.append(m.group(1) or m.group(2))
            continue
        m = _TEXT_INSN.match(line)
        if m and pending:
            vram = int(m.group(1), 16)
            for name in pending:
                out.setdefault(name, vram)
            pending.clear()
    return out


def segments() -> list[Segment]:
    """Main, then the 37 overlays in ``config/overlays.json`` order."""
    root = repo_root()
    main_syms = [root / f for f in MAIN_SYMBOL_FILES]
    segs = [
        Segment(
            "main",
            MAIN_VRAM,
            MAIN_FILE_OFF,
            MAIN_END_OFF - MAIN_FILE_OFF,
            -1,
            MAIN_TEXT_OFF,
            [
                (root / "asm/data/rodata_pre.rodata.s", MAIN_FILE_OFF),
                (root / "asm/data/data.data.s", MAIN_DATA_OFF),
            ],
            root / "asm/text.s",
            main_syms,
        )
    ]
    ovls = json.loads((root / "config/overlays.json").read_text())
    wad = json.loads((root / "config/wad.json").read_text())
    slot_of = {s["name"]: s["slot"] for s in wad["slots"] if s["overlay"]}
    for o in ovls["overlays"]:
        name = o["name"]
        asm = root / "asm/overlays" / name
        cfg = root / "config/overlays"
        segs.append(
            Segment(
                name,
                o["vram"],
                0,
                o["size"],
                slot_of[name],
                o["text_off"],
                [
                    (asm / "data/rodata.rodata.s", 0),
                    (asm / "data/data.data.s", o["data_off"]),
                ],
                asm / "text.s",
                [
                    cfg / f"{name}.symbols.txt",
                    cfg / f"{name}.undefined_syms.auto.txt",
                    cfg / f"{name}.undefined_funcs.auto.txt",
                    *main_syms,
                ],
            )
        )
    return segs


def _value(item: Item, syms: dict[str, int]) -> int:
    arg = item.arg
    m = re.fullmatch(r"([A-Za-z_.$][\w.$]*)\s*(?:([+-])\s*(0x[0-9A-Fa-f]+|\d+))?", arg)
    if m and not re.fullmatch(r"\d.*", arg):
        name, sign, addend = m.groups()
        if name not in syms:
            raise SystemExit(f"{item.path}:{item.lineno}: unresolved symbol {name}")
        v = syms[name]
        if addend:
            v += int(addend, 0) * (-1 if sign == "-" else 1)
        return v
    return int(arg, 0)


def build(seg: Segment) -> tuple[list[Range], list[Item]]:
    """Convert a segment's data asm. Returns its ranges (one per asm file)."""
    laid: list[tuple[int, list[Item]]] = []
    syms: dict[str, int] = {}
    for path, start in seg.parts:
        if not path.exists():
            continue
        items, labels, _ = parse_file(path, start)
        laid.append((start, items))
        for name, off in labels.items():
            syms.setdefault(name, seg.vram + off - seg.base_off)
    for name, vram in text_labels(seg.text).items():
        syms.setdefault(name, vram)
    for name, vram in read_symbols([f for f in seg.sym_files if f.exists()]).items():
        syms.setdefault(name, vram)

    ranges: list[Range] = []
    all_items: list[Item] = []
    for start, items in laid:
        r = Range(start, seg.vram + start - seg.base_off)
        for it in items:
            pad = it.off - (r.off + len(r.data))
            r.data += bytes(pad)
            if it.directive == ".asciz":
                r.data += _asciz_arg(it.arg)
            else:
                fmt = {".word": "<I", ".short": "<H", ".byte": "<B"}[it.directive]
                v = _value(it, syms) & ((1 << (8 * it.size)) - 1)
                r.data += struct.pack(fmt, v)
        if r.data:
            ranges.append(r)
        all_items += items
    return ranges, all_items


def comment_mismatches(seg: Segment) -> list[str]:
    """Items whose bytes or place disagree with spimdisasm's comment."""
    ranges, items = build(seg)
    image = {}
    for r in ranges:
        for i, b in enumerate(r.data):
            image[r.off + i] = b
    bad = []
    for it in items:
        where = f"{it.path.relative_to(repo_root())}:{it.lineno}"
        if it.comment_off != it.off:
            bad.append(f"{where}: placed at 0x{it.off:X}, comment says 0x{it.comment_off:X}")
            continue
        if it.comment_vram != seg.vram + it.off - seg.base_off:
            bad.append(f"{where}: vram comment 0x{it.comment_vram:08X}")
            continue
        if it.comment_bytes is None:
            continue
        got = bytes(image[it.off + i] for i in range(it.size))
        # spimdisasm prints a word's bytes in file order, an .asciz's padded.
        want = it.comment_bytes[: it.size]
        if got != want:
            bad.append(f"{where}: bytes {got.hex().upper()} != comment {want.hex().upper()}")
    return bad


def _c_bytes(data: bytes) -> str:
    rows = []
    for i in range(0, len(data), 16):
        rows.append("  " + ",".join(f"0x{b:02x}" for b in data[i : i + 16]) + ",")
    return "\n".join(rows)


def write_c(output: Path) -> None:
    """Write the generated C: ``g_data_main`` and ``g_data_overlays[]``."""
    segs = segments()
    lines = [
        "/* GENERATED by `open-spyro native data-image` from the data asm — do not edit.",
        " * Each image's data bytes at their PS1 addresses (see data_image.h). */",
        '#include "data_image.h"',
        "",
    ]
    tables = []
    for seg in segs:
        ranges, _ = build(seg)
        ident = re.sub(r"\W", "_", seg.name)
        for i, r in enumerate(ranges):
            lines.append(f"static const uint8_t {ident}_{i}[{len(r.data)}] = {{")
            lines.append(_c_bytes(bytes(r.data)))
            lines.append("};")
        lines.append(f"static const DataRange {ident}_ranges[] = {{")
        for i, r in enumerate(ranges):
            lines.append(f"  {{0x{r.vram:08X}u, {len(r.data)}u, {ident}_{i}}},")
        lines.append("};")
        lines.append("")
        tables.append(
            f'{{"{seg.name}", {seg.wad_slot}, 0x{seg.vram:08X}u, 0x{seg.size:X}u, '
            f"{ident}_ranges, {len(ranges)}}}"
        )
    lines.append(f"const DataImage g_data_main = {tables[0]};")
    lines.append("")
    lines.append("const DataImage g_data_overlays[] = {")
    lines += [f"  {t}," for t in tables[1:]]
    lines.append("};")
    lines.append(f"const int g_data_overlay_count = {len(tables) - 1};")
    output.write_text("\n".join(lines) + "\n")
    print(f"data-image: main + {len(segs) - 1} overlays -> {output}")


def check_build(build_dir: Path) -> list[str]:
    """Ranges that differ from the matching build's EXE and overlay files."""
    bad = []
    for seg in segments():
        if seg.name == "main":
            path = build_dir / "main/SCUS_942.28"
        else:
            path = build_dir / "overlays" / f"{seg.name}.ovl"
        image = path.read_bytes()
        ranges, _ = build(seg)
        for r in ranges:
            got = image[r.off : r.off + len(r.data)]
            if got != r.data:
                at = next(i for i in range(len(r.data)) if i >= len(got) or got[i] != r.data[i])
                bad.append(f"{seg.name}: 0x{r.vram + at:08X} (file 0x{r.off + at:X}) differs")
    return bad
