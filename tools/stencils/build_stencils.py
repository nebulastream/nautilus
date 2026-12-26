#!/usr/bin/env python3
"""Stencil extractor for the tbc copy-and-patch JIT.

Compiles nautilus/src/nautilus/compiler/backends/tbc/jit/TBCStencilSource.cpp for a target triple with a pinned flag
set, turns relocations, magic numbers and register fields into patchable holes, and emits a generated stencil table
(jit/generated/stencils_<arch>_<fmt>.inc) consumed by TBCStencils.cpp.

The register fields are found by compiling the file twice with the operands in different registers and comparing the
instructions: a field that holds the register of operand B in both versions is a hole for operand B. Everything outside
of the holes has to be identical, otherwise the variant is dropped.

The extractor is strict: a relocation kind, symbol, section or use of the frame pointer that it does not recognize is a
hard error at generation time, so surprises in compiler output can never reach the runtime.

Usage:
  build_stencils.py [--clang clang++] [--only TARGET] [--check]

Regenerates every target listed in TARGETS by default (cross-compilation needs no sysroot: the stencil TU is
freestanding). Requires clang >= 19 (preserve_none) and the llvm-readobj and llvm-objdump of the same version.
"""

import argparse
import bisect
import concurrent.futures
import difflib
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
JIT_DIR = REPO_ROOT / "nautilus/src/nautilus/compiler/backends/tbc/jit"
SOURCE = JIT_DIR / "TBCStencilSource.cpp"
# What the stencils are compiled from, for the hash in the generated files.
SOURCES = [SOURCE, JIT_DIR / "TBCStencilOps.hpp", JIT_DIR.parent / "TBCOpcodes.hpp"]
OUT_DIR = JIT_DIR / "generated"
SHIM_INCLUDE = REPO_ROOT / "tools/stencils/include"

# Pinned stencil compile flags. The default small code model makes every operand hole a 32-bit field and every jump a
# direct one: slot offsets and immediates fit, and all stitched code of a program is in one allocation.
CFLAGS = [
    "-c",
    "-O2",
    "-std=c++20",
    "-ffreestanding",
    "-nostdlibinc",
    "-fno-pic",
    "-ffp-contract=off",
    "-fno-jump-tables",
    "-fno-exceptions",
    "-fno-rtti",
    "-fno-asynchronous-unwind-tables",
    "-fomit-frame-pointer",
    "-fno-stack-protector",
    "-ffunction-sections",
]

TARGETS = {
    "x86_64_elf": "x86_64-unknown-linux-gnu",
    "aarch64_elf": "aarch64-unknown-linux-gnu",
    "arm64_macho": "arm64-apple-macos11",
}

# The registers of the parameters that TBC_FIVE permutes in TBCStencilSource.cpp, and the position of each operand in
# them for each value of TBC_STENCIL_ASSIGNMENT.
INT_POSITIONS = {"x86_64": [14, 15, 8, 9, 11], "a64": [22, 23, 24, 25, 26]}
FLOAT_POSITIONS = [0, 1, 2, 3, 4]
ASSIGNMENTS = [{"A": 0, "B": 1, "C": 2, "D": 3}, {"A": 1, "B": 2, "C": 3, "D": 4}]

HOLE_SYMS = {
    "_JIT_A": "A",
    "_JIT_B": "B",
    "_JIT_C": "C",
    "_JIT_D": "D",
    "_JIT_TARGET": "Target",
    "_JIT_CONTINUE": "Continue",
}

# TBC_SLOT_* / 8 and TBC_IMMEDIATE of TBCStencilSource.cpp.
A64_SLOTS = {0xA11: "A", 0xB22: "B", 0xC33: "C", 0xD44: "D"}
A64_IMMEDIATE = 0x5C3D
A64_FRAME_POINTER = 20

# The result shares the register of operand b, c or d (Placement in TBCStencilRuntime.hpp).
PLACES_A = "mrbcd"
PLACES = "mr"

# Sections we silently ignore (metadata; must carry no code or data we need).
IGNORED_SECTIONS = {
    "",
    ".text",
    ".strtab",
    ".symtab",
    ".comment",
    ".note.GNU-stack",
    ".llvm_addrsig",
    ".linker-options",
}


def fail(msg):
    print(f"build_stencils: error: {msg}", file=sys.stderr)
    sys.exit(1)


class Unusable(Exception):
    """This variant cannot be patched; the stitcher then uses another placement."""


class Hole:
    def __init__(self, offset, kind, sym, addend=0):
        self.offset = offset
        self.kind = kind
        self.sym = sym
        self.addend = addend

    def key(self):
        return (self.offset, self.kind, self.sym, self.addend)


class StencilInfo:
    def __init__(self, name, code, holes):
        self.name = name
        self.code = bytearray(code)
        self.holes = sorted(holes, key=Hole.key)


def run(cmd):
    result = subprocess.run(cmd, capture_output=True, text=True)
    if result.returncode != 0:
        fail(f"command failed: {' '.join(map(str, cmd))}\n{result.stderr}")
    return result.stdout


def check_clang_version(clang):
    out = run([clang, "--version"])
    first = out.splitlines()[0]
    for token in first.replace("(", " ").replace(")", " ").split():
        if token[0:1].isdigit() and "." in token:
            major = int(token.split(".")[0])
            if major < 19:
                fail(f"clang >= 19 required for preserve_none (found: {first})")
            return
    fail(f"cannot parse clang version from: {first}")


# ---- object files ---------------------------------------------------------------------------------------------------


def parse_elf(readobj, obj_path):
    """Returns ({name: StencilInfo}, data_image) of an ELF relocatable object; the holes are its relocations."""
    doc = json.loads(run([readobj, "--elf-output-style=JSON", "--sections", "--section-data", "--relocations",
                          "--symbols", str(obj_path)]))[0]
    sections = {wrapper["Section"]["Index"]: wrapper["Section"] for wrapper in doc["Sections"]}
    by_name = {section["Name"]["Name"]: section for section in sections.values()}

    def section_bytes(section):
        return bytes(section["SectionData"]["Bytes"]) if "SectionData" in section else b""

    func_syms = {}
    local_syms = {}
    for wrapper in doc["Symbols"]:
        symbol = wrapper["Symbol"]
        name = symbol["Name"]["Name"]
        if symbol["Type"]["Name"] == "Function" and name.startswith("stencil_"):
            func_syms.setdefault(symbol["Section"]["Name"], []).append(symbol)
        elif name and not name.startswith("stencil_"):
            local_syms[name] = symbol

    # Relocations are reported per .rela section; its Info links the target.
    relocs_by_target = {}
    for group in doc.get("Relocations", []):
        target_index = sections[group["SectionIndex"]]["Info"]
        relocs_by_target.setdefault(target_index, []).extend(e["Relocation"] for e in group["Relocs"])

    # Data image: every rodata section referenced by any stencil relocation, laid out with its required alignment;
    # holes get image offsets.
    data_image = bytearray()
    data_base = {}

    def data_offset_for(name):
        if name not in data_base:
            if name not in by_name:
                fail(f"relocation against unknown data section {name!r}")
            align = max(1, by_name[name].get("AddressAlignment", 1))
            data_image.extend(bytes(-len(data_image) % align))
            data_base[name] = len(data_image)
            data_image.extend(section_bytes(by_name[name]))
        return data_base[name]

    stencils = {}
    for index, section in sections.items():
        name = section["Name"]["Name"]
        if name.startswith((".rela", ".rodata")) or name in IGNORED_SECTIONS:
            continue
        if not name.startswith(".text.stencil_"):
            if section.get("Size", 0) != 0 and section["Type"]["Name"] not in ("SHT_NULL",):
                fail(f"unexpected non-empty section {name!r} ({section['Size']} bytes) — "
                     "stencil bodies must not create data/bss/unwind sections")
            continue
        symbols = func_syms.get(name, [])
        if len(symbols) != 1 or symbols[0]["Value"] != 0:
            fail(f"section {name!r} must contain exactly one stencil function, at its start")
        code = section_bytes(section)[: symbols[0]["Size"]]

        holes = []
        for reloc in relocs_by_target.get(index, []):
            reloc_type = reloc["Type"]["Name"]
            target = reloc["Symbol"]["Name"]
            offset = reloc["Offset"]
            addend = reloc.get("Addend", 0)
            addend -= (addend >> 63) << 64  # reported as unsigned
            sym = HOLE_SYMS.get(target)
            if sym in ("Target", "Continue") and reloc_type in ("R_X86_64_PLT32", "R_X86_64_PC32"):
                holes.append(Hole(offset, "Rel32", sym, addend))
            elif sym in ("Target", "Continue") and reloc_type == "R_AARCH64_JUMP26" and addend == 0:
                holes.append(Hole(offset, "A64Branch26", sym))
            elif sym in ("A", "B", "C", "D") and reloc_type == "R_X86_64_32S":
                holes.append(Hole(offset, "Abs32", sym, addend))
            elif sym in ("A", "B", "C", "D") and reloc_type == "R_X86_64_32":
                # zero-extended to 64 bits: right for slot offsets, not for a negative immediate of a 64-bit operation
                if sym == "C" and re.search(r"_(imm|off)_", name) and "_i32__" not in name:
                    fail(f"{name}: the immediate is zero-extended")
                holes.append(Hole(offset, "Abs32", sym, addend))
            elif reloc_type == "R_X86_64_PC32" and target.startswith(".rodata"):
                holes.append(Hole(offset, "Rel32", "Data", data_offset_for(target) + addend))
            elif (reloc_type == "R_X86_64_PC32" and target in local_syms
                  and local_syms[target]["Section"]["Name"].startswith(".rodata")):
                local = local_syms[target]
                holes.append(Hole(offset, "Rel32", "Data",
                                  data_offset_for(local["Section"]["Name"]) + local["Value"] + addend))
            else:
                fail(f"{name}: unexpected relocation {reloc_type} against {target!r}")
        stencil_name = symbols[0]["Name"]["Name"].removeprefix("stencil_")
        stencils[stencil_name] = StencilInfo(stencil_name, code, holes)

    if not stencils:
        fail("no stencil sections found — wrong object file?")
    return stencils, bytes(data_image)


def parse_macho_arm64(obj_path):
    """Returns ({name: StencilInfo}, data_image) of a Mach-O arm64 relocatable object. Minimal hand-rolled parser
    (llvm-readobj has no JSON output for Mach-O): one __TEXT,__text section sliced at symbol boundaries
    (.subsections_via_symbols); the only relocations are branches to the _JIT_* symbols.
    """
    blob = obj_path.read_bytes()
    magic, cputype, _cpusub, filetype, ncmds, _sizeofcmds, _flags, _res = struct.unpack_from("<IiiIIIII", blob, 0)
    if magic != 0xFEEDFACF:
        fail("not a 64-bit Mach-O object")
    if cputype != 0x0100000C:
        fail("not an arm64 Mach-O object")
    if filetype != 1:  # MH_OBJECT
        fail("not a relocatable Mach-O object")

    sections = []  # (sectname, segname, addr, size, fileoff, align, reloff, nreloc)
    symtab = None
    offset = 32
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", blob, offset)
        if cmd == 0x19:  # LC_SEGMENT_64
            nsects = struct.unpack_from("<I", blob, offset + 64)[0]
            for i in range(nsects):
                so = offset + 72 + i * 80
                sectname = blob[so : so + 16].rstrip(b"\0").decode()
                segname = blob[so + 16 : so + 32].rstrip(b"\0").decode()
                addr, size = struct.unpack_from("<QQ", blob, so + 32)
                fileoff, align, reloff, nreloc = struct.unpack_from("<IIII", blob, so + 48)
                sections.append((sectname, segname, addr, size, fileoff, align, reloff, nreloc))
        elif cmd == 0x2:  # LC_SYMTAB
            symtab = struct.unpack_from("<IIII", blob, offset + 8)  # symoff, nsyms, stroff, strsize
        offset += cmdsize

    if symtab is None:
        fail("Mach-O object has no symbol table")
    symoff, nsyms, stroff, _strsize = symtab

    symbols = []  # (name, n_type, n_sect, n_value)
    for i in range(nsyms):
        n_strx, n_type, n_sect, _n_desc, n_value = struct.unpack_from("<IBBHQ", blob, symoff + i * 16)
        end = blob.index(b"\0", stroff + n_strx)
        symbols.append((blob[stroff + n_strx : end].decode(), n_type, n_sect, n_value))

    text = next((s for s in sections if s[0] == "__text" and s[1] == "__TEXT"), None)
    if text is None:
        fail("Mach-O object has no __TEXT,__text section")
    _, _, text_addr, text_size, text_off, _, text_reloff, text_nreloc = text
    for sectname, segname, _, size, *_rest in sections:
        if size != 0 and (sectname, segname) != ("__text", "__TEXT") and segname != "__LD":
            fail(f"unexpected non-empty Mach-O section {segname},{sectname} — "
                 "stencil bodies must not create data/const sections on arm64-macho")

    # Function boundaries: defined symbols in __text, sorted by address.
    funcs = sorted((v - text_addr, name) for name, n_type, n_sect, v in symbols
                   if n_sect == 1 and (n_type & 0x0E) == 0x0E and name.startswith("_stencil_"))
    if not funcs:
        fail("no stencil symbols found in Mach-O __text")
    starts = [start for start, _ in funcs]
    ends = starts[1:] + [text_size]
    holes = [[] for _ in funcs]
    for i in range(text_nreloc):
        r_address, r_info = struct.unpack_from("<iI", blob, text_reloff + i * 8)
        target = symbols[r_info & 0xFFFFFF][0].removeprefix("_")  # Mach-O prefixes C symbols with '_'
        r_extern = (r_info >> 27) & 1
        r_type = (r_info >> 28) & 0xF
        if r_type != 2 or not r_extern or HOLE_SYMS.get(target) not in ("Target", "Continue"):  # ARM64_RELOC_BRANCH26
            fail(f"unexpected Mach-O relocation type {r_type} against {target!r} at __text+{r_address:#x}")
        func = bisect.bisect_right(starts, r_address) - 1
        holes[func].append(Hole(r_address - starts[func], "A64Branch26", HOLE_SYMS[target]))

    stencils = {}
    for i, (start, name) in enumerate(funcs):
        name = name.removeprefix("_stencil_")
        stencils[name] = StencilInfo(name, blob[text_off + start : text_off + ends[i]], holes[i])
    return stencils, b""


def x86_instruction_starts(objdump, obj_path):
    """{stencil name: [(offset, text)]} from the disassembly."""
    result = {}
    current = None
    for line in run([objdump, "-d", "--no-show-raw-insn", str(obj_path)]).splitlines():
        if match := re.match(r"[0-9a-f]+ <stencil_(\w+)>:", line):
            current = result.setdefault(match.group(1), [])
        elif current is not None and (match := re.match(r"\s*([0-9a-f]+):\s+(.*)", line)):
            current.append((int(match.group(1), 16), match.group(2)))
    return result


# ---- x86-64 register fields -----------------------------------------------------------------------------------------


def x86_register_fields(code, start, end):
    """The register fields of the instruction in code[start:end]: (byte offset, shift, REX bit, value, whether it is the
    base of a memory operand without a displacement), and the offset of its REX prefix (None without one)."""
    at = start
    while code[at] in (0x66, 0xF2, 0xF3):
        at += 1
    rex_at = None
    rex = 0
    if 0x40 <= code[at] <= 0x4F:
        rex_at, rex = at, code[at]
        at += 1
    opcode = code[at]
    at += 1
    two_byte = opcode == 0x0F
    if two_byte:
        opcode = code[at]
        at += 1
        if opcode in (0x38, 0x3A):
            opcode = (opcode << 8) | code[at]
            at += 1
            has_modrm, extension = True, False
        elif 0xC8 <= opcode <= 0xCF:  # bswap
            return [(at - 1, 0, 0, (opcode & 7) | (rex & 1) << 3, False)], rex_at
        else:
            has_modrm = not (0x80 <= opcode <= 0x8F or opcode == 0x0B)
            extension = opcode in (0x71, 0x72, 0x73, 0xBA) or 0x90 <= opcode <= 0x9F
    else:
        if 0x50 <= opcode <= 0x5F or 0xB0 <= opcode <= 0xBF or 0x90 < opcode <= 0x97:
            return [(at - 1, 0, 0, (opcode & 7) | (rex & 1) << 3, False)], rex_at
        has_modrm = ((opcode < 0x40 and (opcode & 7) < 4) or opcode in (0x63, 0x69, 0x6B) or 0x80 <= opcode <= 0x8F
                     or opcode in (0xC0, 0xC1, 0xC6, 0xC7) or 0xD0 <= opcode <= 0xD3 or opcode in (0xF6, 0xF7, 0xFE, 0xFF))
        extension = opcode in (0x80, 0x81, 0x83, 0x8F, 0xC0, 0xC1, 0xC6, 0xC7, 0xD0, 0xD1, 0xD2, 0xD3, 0xF6, 0xF7, 0xFE,
                               0xFF)
    if not has_modrm:
        return [], rex_at
    fields = []
    modrm = code[at]
    mod, reg, rm = modrm >> 6, (modrm >> 3) & 7, modrm & 7
    if not extension:
        fields.append((at, 3, 2, reg | (rex & 4) << 1, False))
    if mod == 3 or rm != 4:
        if mod != 0 or rm != 5:  # otherwise relative to rip
            fields.append((at, 0, 0, rm | (rex & 1) << 3, mod == 0))
    else:
        sib = code[at + 1]
        index, base = ((sib >> 3) & 7) | (rex & 2) << 2, (sib & 7) | (rex & 1) << 3
        if index != 4:
            fields.append((at + 1, 3, 1, index, False))
        if mod != 0 or (sib & 7) != 5:
            fields.append((at + 1, 0, 0, base, mod == 0))
    assert at < end
    return fields, rex_at


# The pins that no stencil reads or writes: what `Registers::kIntPins` (TBCEmitter.hpp) has beyond the operands.
X86_UNTOUCHED = re.compile(r"%(rbx|ebx|bx|bl|bh|r10[dwb]?)\b")
# The stitcher encodes these itself for x86-64, so one of their operands can be in rbp, which a base cannot be if there
# is no displacement.
HAND_ENCODED_X86 = re.compile(r"(ADD|ADDR|ADDX|LOAD|LOADX|STORE|STOREX)_")


def operand_of(values, positions):
    """The operand whose registers in the two assignments are `values`."""
    for operand in "ABCD":
        if all(value == positions[assignment[operand]] for value, assignment in zip(values, ASSIGNMENTS)):
            return operand
    return None


X86_REGISTER_KINDS = {(0, 0): "X64RegLow", (3, 1): "X64RegIndex", (3, 2): "X64RegHigh"}


def add_register_holes_x86(first, second, starts_first, starts_second):
    """Turns the register fields of `first` into holes by comparing it with `second`."""
    if any("%rsp" in text or "%rbp" in text or "call" in text for _, text in starts_first):
        fail(f"{first.name}: a stencil must not use the stack")
    if any(X86_UNTOUCHED.search(text) for _, text in starts_first):
        fail(f"{first.name}: uses a register that the stitcher keeps values in")
    offsets = [offset for offset, _ in starts_first]
    if len(first.code) != len(second.code) or offsets != [offset for offset, _ in starts_second]:
        raise Unusable
    if [h.key() for h in first.holes] != [h.key() for h in second.holes]:
        raise Unusable
    masked = [bytearray(first.code), bytearray(second.code)]
    for start, end in zip(offsets, offsets[1:] + [len(first.code)]):
        fields_first, rex_first = x86_register_fields(first.code, start, end)
        fields_second, rex_second = x86_register_fields(second.code, start, end)
        if rex_first != rex_second or [f[:3] for f in fields_first] != [f[:3] for f in fields_second]:
            raise Unusable
        for (at, shift, rex_bit, value0, bare_base), (_, _, _, value1, _) in zip(fields_first, fields_second):
            operand = (operand_of((value0, value1), INT_POSITIONS["x86_64"])
                       or operand_of((value0, value1), FLOAT_POSITIONS))
            if operand is None:
                continue  # a fixed register; if it is not the same in both, the comparison below fails
            if bare_base and not HAND_ENCODED_X86.match(first.name):
                fail(f"{first.name}: operand {operand} is a base without a displacement, which cannot be rbp")
            distance = 0
            if value0 >= 8:
                distance = at - rex_first
                for code in masked:
                    code[rex_first] &= ~(1 << rex_bit)
            for code in masked:
                code[at] &= ~(7 << shift)
            first.holes.append(Hole(at, X86_REGISTER_KINDS[(shift, rex_bit)], operand, distance))
    if masked[0] != masked[1]:
        raise Unusable
    first.code = masked[0]
    first.holes.sort(key=Hole.key)


# ---- AArch64 fields -------------------------------------------------------------------------------------------------


def words_of(code):
    return list(struct.unpack(f"<{len(code) // 4}I", code))


def add_holes_a64(first, second):
    """Turns register fields, slot offsets and the immediate of `first` into holes by comparing it with `second`."""
    if len(first.code) != len(second.code) or [h.key() for h in first.holes] != [h.key() for h in second.holes]:
        raise Unusable
    branches = {hole.offset for hole in first.holes}
    result = []
    for i, words in enumerate(zip(words_of(first.code), words_of(second.code))):
        offset = 4 * i
        masked = list(words)
        if offset not in branches:
            for shift in (0, 5, 10, 16):
                values = tuple((word >> shift) & 31 for word in words)
                operand = operand_of(values, INT_POSITIONS["a64"]) or operand_of(values, FLOAT_POSITIONS)
                if operand is not None:
                    masked = [word & ~(31 << shift) for word in masked]
                    first.holes.append(Hole(offset, "A64Reg", operand, shift))
        if masked[0] != masked[1]:
            raise Unusable
        word = masked[0]
        if (word & 0xFB800000) == 0xF9000000 and (word >> 5) & 31 == A64_FRAME_POINTER:  # ldr/str (x or d), [x20, #n]
            slot = (word >> 10) & 0xFFF
            if slot not in A64_SLOTS:
                fail(f"{first.name}: access of an unknown slot {slot:#x}")
            first.holes.append(Hole(offset, "A64Slot", A64_SLOTS[slot]))
            word &= ~(0xFFF << 10)
        elif (word & 0xFFFFFFE0) == 0xD2800000 | A64_IMMEDIATE << 5:  # mov x?, #TBC_IMMEDIATE
            first.holes.append(Hole(offset, "A64Imm16", "C"))
            word &= ~(0xFFFF << 5)
        elif offset not in branches and (word >> 5) & 31 in (A64_FRAME_POINTER, 31) and (word >> 24) & 0x0A == 0x08:
            fail(f"{first.name}: unexpected memory access through the frame or stack pointer at {offset}")
        result.append(word)
    first.code = bytearray(struct.pack(f"<{len(result)}I", *result))
    first.holes.sort(key=Hole.key)


# ---- jumps at the end -----------------------------------------------------------------------------------------------
#
# A jump to _JIT_CONTINUE at the end of a stencil is dropped, because the code of the next instruction follows.
# The compiler lays out `if (c) goto TARGET; goto CONTINUE` as a conditional jump to CONTINUE and a jump to TARGET:
# inverting the condition makes the common path of a branch one jump shorter.


def hole_at(stencil, offset, kind):
    return next((h for h in stencil.holes if h.offset == offset and h.kind == kind), None)


def drop_last_jump(stencil, size, hole):
    stencil.holes.remove(hole)
    del stencil.code[-size:]


def x86_local_targets(stencil, offsets):
    targets = []
    relocated = {hole.offset for hole in stencil.holes}
    for at in offsets:
        opcode = stencil.code[at]
        if 0x70 <= opcode <= 0x7F or opcode == 0xEB:
            targets.append(at + 2 + struct.unpack_from("<b", stencil.code, at + 1)[0])
        elif opcode == 0xE9 and at + 1 not in relocated:
            targets.append(at + 5 + struct.unpack_from("<i", stencil.code, at + 1)[0])
        elif opcode == 0x0F and 0x80 <= stencil.code[at + 1] <= 0x8F and at + 2 not in relocated:
            targets.append(at + 6 + struct.unpack_from("<i", stencil.code, at + 2)[0])
    return targets


def finish_jumps_x86(stencil, offsets):
    code = stencil.code
    size = len(code)
    last = hole_at(stencil, size - 4, "Rel32")
    if last is None or code[size - 5] != 0xE9:
        fail(f"{stencil.name}: does not end in a jump")
    if last.sym == "Target":
        targets = x86_local_targets(stencil, offsets)
        inner = hole_at(stencil, size - 9, "Rel32")
        if (inner is not None and inner.sym == "Continue" and size - 11 in offsets and code[size - 11] == 0x0F
                and 0x80 <= code[size - 10] <= 0x8F and size - 5 not in targets):
            code[size - 10] ^= 1
            inner.sym, last.sym = "Target", "Continue"
        elif (inner is not None and inner.sym == "Continue" and code[size - 14 : size - 9] == b"\x75\x02\x7b\x05\xe9"
              and size - 14 in offsets and targets.count(size - 5) == 1 and targets.count(size - 10) == 1):
            # jne C; jnp T; C: jmp CONTINUE; T: jmp TARGET (equal floats) -> jne C; jnp TARGET; C: jmp CONTINUE
            code[size - 14 :] = b"\x75\x06\x0f\x8b\0\0\0\0\xe9\0\0\0\0"
            inner.offset, inner.sym = size - 10, "Target"
            last.offset, last.sym = size - 5, "Continue"
    if last.sym == "Continue":
        drop_last_jump(stencil, 5, last)


def finish_jumps_a64(stencil):
    words = words_of(stencil.code)
    count = len(words)
    last = hole_at(stencil, 4 * count - 4, "A64Branch26")
    if last is None:
        fail(f"{stencil.name}: does not end in a branch")
    if last.sym == "Target":
        targets = []
        for i, word in enumerate(words):
            if (word & 0xFF000010) == 0x54000000 or (word & 0x7E000000) == 0x34000000:  # b.cond, cbz/cbnz
                targets.append((i, i + (((word >> 5) & 0x7FFFF) ^ 0x40000) - 0x40000))
            elif (word & 0x7E000000) == 0x36000000:  # tbz/tbnz
                targets.append((i, i + (((word >> 5) & 0x3FFF) ^ 0x2000) - 0x2000))
        inner = hole_at(stencil, 4 * count - 8, "A64Branch26")
        near = [branch for branch in targets if branch[1] >= count - 2]
        if inner is not None and inner.sym == "Continue" and near == [(count - 3, count - 1)]:
            words[count - 3] ^= 1 if (words[count - 3] & 0xFF000010) == 0x54000000 else 1 << 24
            inner.sym, last.sym = "Target", "Continue"
            stencil.code = bytearray(struct.pack(f"<{count}I", *words))
    if last.sym == "Continue":
        drop_last_jump(stencil, 4, last)


# ---- output ---------------------------------------------------------------------------------------------------------


# HoleKind and HoleSym of TBCStencilRuntime.hpp, in the order of the enumerators.
HOLE_KINDS = ["Abs32", "Rel32", "X64RegLow", "X64RegIndex", "X64RegHigh", "A64Branch26", "A64Slot", "A64Imm16", "A64Reg"]
HOLE_SYMBOLS = ["A", "B", "C", "D", "Target", "Continue", "Data"]


def packed_hole(hole):
    """The encoding of StencilHole (TBCStencilRuntime.hpp)."""
    if not (0 <= hole.offset < 1 << 8 and -(1 << 15) <= hole.addend < 1 << 15):
        fail(f"hole at {hole.offset} with addend {hole.addend} does not fit its encoding")
    return hole.offset | HOLE_KINDS.index(hole.kind) << 8 | HOLE_SYMBOLS.index(hole.sym) << 12 | (hole.addend & 0xFFFF) << 16


def placement_code(letters):
    a, b, c, d = letters
    return PLACES_A.index(a) + 5 * (PLACES.index(b) + 2 * (PLACES.index(c) + 2 * PLACES.index(d)))


def emit_inc(stencils, data_image, triple, clang_version, out_path):
    # `out_path` is where the table is written; `--check` points it into a scratch directory
    digest = hashlib.sha256()
    for source in SOURCES:
        digest.update(source.read_bytes())

    code = bytearray()
    holes = []
    unique = {}  # (code, holes) -> index: many opcodes differ only in the signedness of a type
    rows = []
    opcodes = {}
    for stencil in sorted(stencils, key=lambda s: s.name):
        key = (bytes(stencil.code), tuple(h.key() for h in stencil.holes))
        if key not in unique:
            unique[key] = len(rows)
            rows.append(f"{{{len(code)},{len(stencil.code)},{len(holes)},{len(stencil.holes)}}},")
            code.extend(stencil.code)
            holes.extend(stencil.holes)
        opcode, letters = stencil.name.rsplit("__", 1)
        opcodes.setdefault(opcode, []).append((placement_code(letters), unique[key]))

    lines = [
        "// Generated by tools/stencils/build_stencils.py — DO NOT EDIT.",
        f"// target: {triple}",
        f"// compiler: {clang_version}",
        f"// sources: {', '.join(source.name for source in SOURCES)} sha256:{digest.hexdigest()[:16]}",
        f"// {len(opcodes)} opcodes, {len(stencils)} variants, {len(rows)} stencils, {len(code)} code bytes, "
        f"{len(holes)} holes, data image: {len(data_image)} bytes",
        "// clang-format off",
        "",
    ]

    def table(declaration, items, per_line):
        lines.append(f"static constexpr {declaration} = {{")
        for i in range(0, len(items), per_line):
            lines.append("".join(items[i : i + per_line]))
        lines.append("};")
        lines.append("")

    table("unsigned char kCode[]", [f"{b}," for b in code + bytes(16)], 32)  # kStencilPadding
    table("StencilHole kHoles[]", [f"0x{packed_hole(h):x}," for h in holes], 12)
    table("StencilRow kStencils[]", rows, 8)
    variants = []
    names = []
    for opcode, placements in sorted(opcodes.items()):  # TBCStencils.cpp searches them by name
        names.append(f'{{"{opcode}",{len(variants)},{len(placements)}}},')
        variants.extend(f"{{{placement},{index}}}," for placement, index in sorted(placements))
    table("StencilVariant kVariants[]", variants, 14)
    table("StencilOpcode kOpcodes[]", names, 4)
    if data_image:
        table("unsigned char kData[]", [f"{b}," for b in data_image], 32)
    data_ref = "kData, sizeof(kData)" if data_image else "nullptr, 0"
    lines.append(f"static constexpr StencilTable kTable = {{kCode, kHoles, kStencils, {len(rows)}, kVariants, kOpcodes, "
                 f"{len(names)}, {data_ref}}};")
    lines.append("")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines))
    print(f"wrote {out_path} ({len(opcodes)} opcodes, {len(stencils)} variants, {len(rows)} stencils, "
          f"{len(code)} code bytes)")


def is_meaningless(code):
    """`return 0`: the placement makes no sense for the opcode (TBC_STENCIL)."""
    return code == b"\x31\xc0\xc3" or struct.unpack_from("<I", code, len(code) - 4)[0] == 0xD65F03C0


def compile_object(clang, triple, assignment, out):
    run([clang, f"--target={triple}", *CFLAGS, f"-DTBC_STENCIL_ASSIGNMENT={assignment}",
         "-I", str(REPO_ROOT / "nautilus/src"), "-I", str(SHIM_INCLUDE), str(SOURCE), "-o", str(out)])


def build_target(tools, target_key, triple, clang_version, objects, out_dir):
    x86 = target_key.startswith("x86_64")
    parsed = [parse_macho_arm64(path) if target_key.endswith("_macho") else parse_elf(tools["readobj"], path)
              for path in objects]
    (first, data_image), (second, second_image) = parsed
    if data_image != second_image or first.keys() != second.keys():
        fail(f"{target_key}: the register assignments differ in more than the registers")
    starts = [x86_instruction_starts(tools["objdump"], path) for path in objects] if x86 else None

    stencils = []
    dropped = []
    for name, stencil in first.items():
        if is_meaningless(stencil.code):
            continue
        try:
            if x86:
                add_register_holes_x86(stencil, second[name], starts[0][name], starts[1][name])
                finish_jumps_x86(stencil, {offset for offset, _ in starts[0][name]})
            else:
                add_holes_a64(stencil, second[name])
                finish_jumps_a64(stencil)
        except Unusable:
            dropped.append(name)
            continue
        letters = name.rsplit("__", 1)[1]
        registers = {hole.sym for hole in stencil.holes if "Reg" in hole.kind}
        # `rrmm` has to have holes for A and B; `brmm` writes A to the register of B
        expected = {operand for operand, place in zip("ABCD", letters) if place == "r"}
        if registers != expected and stencil.code:  # an identity cast in place needs no code
            fail(f"{name}: holes for registers {sorted(registers)}, expected {sorted(expected)}")
        stencils.append(stencil)
    in_memory = [name for name in dropped if set(name.rsplit("__", 1)[1]) == {"m"}]
    if in_memory:
        fail(f"{target_key}: no usable code for {', '.join(in_memory)}")
    if dropped:
        print(f"{target_key}: dropped {len(dropped)} variants: {', '.join(sorted(dropped))}")
    emit_inc(stencils, data_image, triple, clang_version, out_dir / f"stencils_{target_key}.inc")


def build(tools, targets, clang_version, out_dir):
    with tempfile.TemporaryDirectory() as tmp:
        jobs = {(key, k): Path(tmp) / f"{key}_{k}.o" for key in targets for k in range(len(ASSIGNMENTS))}
        with concurrent.futures.ThreadPoolExecutor(max_workers=min(4, os.cpu_count() or 1)) as pool:
            list(pool.map(lambda job: compile_object(tools["clang"], targets[job[0][0]], job[0][1], job[1]),
                          jobs.items()))
        for key, triple in targets.items():
            build_target(tools, key, triple, clang_version, [jobs[key, k] for k in range(len(ASSIGNMENTS))], out_dir)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--clang", default=None, help="clang++ >= 19 (default: newest found on PATH)")
    parser.add_argument("--readobj", default=None, help="llvm-readobj (default: matches --clang)")
    parser.add_argument("--objdump", default=None, help="llvm-objdump (default: matches --clang)")
    parser.add_argument("--only", choices=sorted(TARGETS), help="regenerate a single target")
    parser.add_argument("--check", action="store_true",
                        help="regenerate into a scratch directory and fail if a checked-in table differs "
                             "(the `// compiler:` line is ignored: the code bytes are what must match)")
    args = parser.parse_args()

    tools = {"clang": args.clang}
    if tools["clang"] is None:
        for candidate in ("clang++-21", "clang++-20", "clang++-19", "clang++"):
            if shutil.which(candidate):
                tools["clang"] = candidate
                break
        else:
            fail("no clang++ found on PATH; pass --clang")
    suffix = tools["clang"].removeprefix("clang++")
    for tool, chosen in (("readobj", args.readobj), ("objdump", args.objdump)):
        tools[tool] = chosen or (f"llvm-{tool}{suffix}" if shutil.which(f"llvm-{tool}{suffix}") else f"llvm-{tool}")

    check_clang_version(tools["clang"])
    clang_version = run([tools["clang"], "--version"]).splitlines()[0].strip()

    targets = {args.only: TARGETS[args.only]} if args.only else TARGETS
    if not args.check:
        build(tools, targets, clang_version, OUT_DIR)
        return

    stale = []
    with tempfile.TemporaryDirectory() as scratch:
        build(tools, targets, clang_version, Path(scratch))
        for target_key in targets:
            name = f"stencils_{target_key}.inc"
            checked_in = (OUT_DIR / name).read_text().splitlines() if (OUT_DIR / name).exists() else []
            fresh = (Path(scratch) / name).read_text().splitlines()
            drop = lambda lines: [line for line in lines if not line.startswith("// compiler:")]
            if drop(checked_in) != drop(fresh):
                stale.append(name)
                diff = difflib.unified_diff(drop(checked_in), drop(fresh), f"checked-in/{name}", f"fresh/{name}",
                                            lineterm="", n=1)
                print("\n".join(list(diff)[:40]))
    if stale:
        fail("stale stencil tables: " + ", ".join(stale) + "; run `python3 tools/stencils/build_stencils.py` "
             "and commit the result in its own commit")
    print(f"stencil tables are current ({len(targets)} targets)")


if __name__ == "__main__":
    main()
