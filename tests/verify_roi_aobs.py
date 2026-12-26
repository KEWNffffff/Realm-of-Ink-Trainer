#!/usr/bin/env python3
"""
Read-only verification of Realm of Ink GameAssembly.dll SHA-256 integrity,
PE 'il2cpp' section layout, AOB & patch bytes parsed directly from
../src/core/roi_patches.h, uniqueness across both 'il2cpp' and the entire
GameAssembly.dll binary (pre-patch and simulated post-patch), and opcode
confirmation at RVA 0x00B0E1CC. NEVER modifies GameAssembly.dll on disk.
"""

from __future__ import annotations

import hashlib
import os
import re
import struct
import sys
from dataclasses import dataclass
from typing import List, Optional, Tuple

EXPECTED_SHA256 = "c1ae4c3c54b5979120e9ecb2e45512e5d93dd10b75e3b3f45d7b925a8aae5131"
EXPECTED_AOB_RVA = 0x00B0E1AA
EXPECTED_PATCH_OFFSET = 34
EXPECTED_PATCH_RVA = 0x00B0E1CC
EXPECTED_ORIG_BYTES = bytes.fromhex("48 8B 15 3D FE 41 04 48 8B CB E8 E5 87 9E FF EB 1B")
EXPECTED_PATCH_BYTES = bytes.fromhex("F6 47 70 01 74 0B C7 87 40 02 00 00 00 00 80 3F 90")


@dataclass(frozen=True)
class ParsedHeaderPatchSpec:
    patch_id: str
    module_name: str
    section_name: str
    pattern: str
    patch_offset: int
    orig_bytes: bytes
    patch_bytes: bytes


def parse_byte_initializer_list(body: str) -> bytes:
    tokens = re.findall(r"0x([0-9A-Fa-f]{1,2})", body)
    if not tokens:
        raise ValueError(f"Failed to extract hex byte list from: {body!r}")
    return bytes(int(t, 16) for t in tokens)


def parse_roi_patches_header(header_path: str) -> ParsedHeaderPatchSpec:
    if not os.path.isfile(header_path):
        raise FileNotFoundError(f"roi_patches.h not found at: {header_path}")

    with open(header_path, "r", encoding="utf-8") as f:
        text = f.read()

    # Strip C/C++ line and block comments before parsing literals.
    text_no_comments = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text_no_comments = re.sub(r"//[^\n]*", "", text_no_comments)

    fn_match = re.search(
        r"CreateRoiLockHpPatchSpecs\s*\([^)]*\)\s*\{(?P<body>.*)\}",
        text_no_comments,
        flags=re.S,
    )
    if not fn_match:
        raise ValueError("Could not locate CreateRoiLockHpPatchSpecs() in roi_patches.h")
    body = fn_match.group("body")

    # Support either designated field assignments (spec.id = ...) or aggregate PatchSpec{...} initialization.
    m_id = re.search(r'\.id\s*=\s*"([^"]+)"', body)
    m_mod = re.search(r'\.moduleName\s*=\s*L"([^"]+)"', body)
    m_sec = re.search(r'\.sectionName\s*=\s*"([^"]+)"', body)
    m_off = re.search(r'\.patchOffsetInAob\s*=\s*(0x[0-9A-Fa-f]+|\d+)', body)
    m_orig = re.search(r'\.origBytes\s*=\s*\{([^}]+)\}', body)
    m_patch = re.search(r'\.patchBytes\s*=\s*\{([^}]+)\}', body)
    m_aob = re.search(r'\.aobPattern\s*=\s*((?:"[^"]*"\s*)+)', body)

    if all([m_id, m_mod, m_sec, m_off, m_orig, m_patch, m_aob]):
        patch_id = m_id.group(1)
        module_name = m_mod.group(1)
        section_name = m_sec.group(1)
        patch_offset = int(m_off.group(1), 0)
        orig_bytes = parse_byte_initializer_list(m_orig.group(1))
        patch_bytes = parse_byte_initializer_list(m_patch.group(1))
        pattern = "".join(re.findall(r'"([^"]*)"', m_aob.group(1)))
        return ParsedHeaderPatchSpec(
            patch_id=patch_id,
            module_name=module_name,
            section_name=section_name,
            pattern=pattern,
            patch_offset=patch_offset,
            orig_bytes=orig_bytes,
            patch_bytes=patch_bytes,
        )

    # Fallback: aggregate PatchSpec{ "id", L"GameAssembly.dll", "il2cpp", "AOB...", 34, {...}, {...} }
    agg_match = re.search(
        r'(?:PatchSpec)?\s*\{\s*'
        r'"(?P<id>[^"]+)"\s*,\s*'
        r'L"(?P<mod>[^"]+)"\s*,\s*'
        r'"(?P<sec>[^"]+)"\s*,\s*'
        r'(?P<aob>(?:"[^"]*"\s*)+),\s*'
        r'(?P<off>0x[0-9A-Fa-f]+|\d+)\s*,\s*'
        r'\{(?P<orig>[^}]+)\}\s*,\s*'
        r'\{(?P<patch>[^}]+)\}\s*,?\s*\}',
        body,
        flags=re.S,
    )
    if not agg_match:
        raise ValueError("Could not parse PatchSpec literal in CreateRoiLockHpPatchSpecs()")

    pattern = "".join(re.findall(r'"([^"]*)"', agg_match.group("aob")))
    return ParsedHeaderPatchSpec(
        patch_id=agg_match.group("id"),
        module_name=agg_match.group("mod"),
        section_name=agg_match.group("sec"),
        pattern=pattern,
        patch_offset=int(agg_match.group("off"), 0),
        orig_bytes=parse_byte_initializer_list(agg_match.group("orig")),
        patch_bytes=parse_byte_initializer_list(agg_match.group("patch")),
    )


def parse_aob(pattern: str) -> List[Optional[int]]:
    parsed: List[Optional[int]] = []
    for tok in pattern.strip().split():
        if tok in ("?", "??"):
            parsed.append(None)
        else:
            if len(tok) != 2:
                raise ValueError(f"Invalid AOB token: {tok!r}")
            parsed.append(int(tok, 16))
    if not parsed:
        raise ValueError("Empty AOB pattern")
    return parsed


def find_longest_fixed_run(pat: List[Optional[int]]) -> Tuple[int, bytes]:
    best_start = -1
    best_len = 0
    cur_start = -1
    cur_len = 0
    for i, val in enumerate(pat):
        if val is not None:
            if cur_len == 0:
                cur_start = i
            cur_len += 1
            if cur_len > best_len:
                best_start = cur_start
                best_len = cur_len
        else:
            cur_len = 0
    if best_len == 0:
        raise ValueError("All-wildcard AOB pattern is not allowed")
    fixed_bytes = bytes(pat[best_start : best_start + best_len])  # type: ignore[arg-type]
    return best_start, fixed_bytes


def scan_aob(buf: bytes | bytearray, pat: List[Optional[int]]) -> List[int]:
    pat_len = len(pat)
    if len(buf) < pat_len:
        return []

    anchor_offset, anchor_bytes = find_longest_fixed_run(pat)
    matches: List[int] = []
    search_pos = anchor_offset
    max_start = len(buf) - pat_len

    while True:
        idx = buf.find(anchor_bytes, search_pos)
        if idx == -1:
            break
        start = idx - anchor_offset
        if start > max_start:
            break
        matched = True
        for j, expected in enumerate(pat):
            if expected is not None and buf[start + j] != expected:
                matched = False
                break
        if matched:
            matches.append(start)
        search_pos = idx + 1

    return matches


def parse_pe_section(pe_data: bytes, target_section: str) -> Tuple[int, int, int, int, int]:
    if len(pe_data) < 0x40 or pe_data[:2] != b"MZ":
        raise ValueError("Not a valid MZ executable")
    e_lfanew = struct.unpack_from("<I", pe_data, 0x3C)[0]
    if pe_data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError("Not a valid PE header")

    num_sections = struct.unpack_from("<H", pe_data, e_lfanew + 6)[0]
    opt_header_size = struct.unpack_from("<H", pe_data, e_lfanew + 20)[0]
    magic = struct.unpack_from("<H", pe_data, e_lfanew + 24)[0]
    if magic != 0x20B:
        raise ValueError(f"Expected PE32+ (x64) optional header, got 0x{magic:x}")

    sec_table_offset = e_lfanew + 24 + opt_header_size
    target_bytes = target_section.encode("ascii")
    for i in range(num_sections):
        off = sec_table_offset + i * 40
        raw_name = pe_data[off : off + 8].split(b"\x00", 1)[0]
        if raw_name == target_bytes:
            vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", pe_data, off + 8)
            characteristics = struct.unpack_from("<I", pe_data, off + 36)[0]
            return vaddr, vsize, rptr, rsize, characteristics

    raise ValueError(f"Section {target_section!r} not found")


def decode_and_confirm_bytes(orig_bytes: bytes, patch_bytes: bytes) -> None:
    if orig_bytes != EXPECTED_ORIG_BYTES:
        raise ValueError(
            f"origBytes mismatch vs SPEC: expected {EXPECTED_ORIG_BYTES.hex(' ')}, "
            f"got {orig_bytes.hex(' ')}"
        )
    if patch_bytes != EXPECTED_PATCH_BYTES:
        raise ValueError(
            f"patchBytes mismatch vs SPEC: expected {EXPECTED_PATCH_BYTES.hex(' ')}, "
            f"got {patch_bytes.hex(' ')}"
        )

    # Confirm exact machine-code decoding of origBytes (17B):
    #   0..6   : 48 8B 15 <disp32>  mov rdx, QWORD PTR [rip+disp32]
    #   7..9   : 48 8B CB           mov rcx, rbx
    #   10..14 : E8 <rel32>         call <rel32>
    #   15..16 : EB 1B              jmp +0x1B
    assert orig_bytes[0:3] == b"\x48\x8B\x15"
    assert orig_bytes[7:10] == b"\x48\x8B\xCB"
    assert orig_bytes[10] == 0xE8
    assert orig_bytes[15:17] == b"\xEB\x1B"

    # Confirm exact machine-code decoding of patchBytes (17B):
    #   0..3   : F6 47 70 01                 test BYTE PTR [rdi+0x70], 0x1
    #   4..5   : 74 0B                       je +0x0B (lands at +17)
    #   6..15  : C7 87 40 02 00 00 00 00 80 3F  mov DWORD PTR [rdi+0x240], 1.0f
    #   16     : 90                          nop
    assert patch_bytes[0:4] == b"\xF6\x47\x70\x01"
    assert patch_bytes[4:6] == b"\x74\x0B"
    assert patch_bytes[6:12] == b"\xC7\x87\x40\x02\x00\x00"
    locked_val = struct.unpack_from("<f", patch_bytes, 12)[0]
    if locked_val != 1.0:
        raise ValueError(f"Expected locked_hpPercent immediate == 1.0f, got {locked_val}")
    assert patch_bytes[16] == 0x90


def resolve_default_game_assembly_path() -> str:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    return os.path.abspath(os.path.join(script_dir, "..", "..", "GameAssembly.dll"))


def resolve_default_header_path() -> str:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    return os.path.abspath(os.path.join(script_dir, "..", "src", "core", "roi_patches.h"))


def main() -> int:
    game_asm_path = sys.argv[1] if len(sys.argv) > 1 else resolve_default_game_assembly_path()
    header_path = sys.argv[2] if len(sys.argv) > 2 else resolve_default_header_path()

    if not os.path.isfile(game_asm_path):
        print(f"FAIL: GameAssembly.dll not found at: {game_asm_path}", file=sys.stderr)
        return 1

    spec = parse_roi_patches_header(header_path)
    if spec.patch_id != "player_lock_hp_refresh":
        print(f"FAIL: unexpected patch id {spec.patch_id!r}", file=sys.stderr)
        return 1
    if spec.module_name != "GameAssembly.dll":
        print(f"FAIL: unexpected moduleName {spec.module_name!r}", file=sys.stderr)
        return 1
    if spec.section_name != "il2cpp":
        print(f"FAIL: unexpected sectionName {spec.section_name!r}", file=sys.stderr)
        return 1
    if spec.patch_offset != EXPECTED_PATCH_OFFSET:
        print(
            f"FAIL: patchOffsetInAob mismatch: expected {EXPECTED_PATCH_OFFSET}, got {spec.patch_offset}",
            file=sys.stderr,
        )
        return 1

    decode_and_confirm_bytes(spec.orig_bytes, spec.patch_bytes)
    pat = parse_aob(spec.pattern)
    print(
        f"[PASS] Parsed roi_patches.h spec '{spec.patch_id}' "
        f"(len={len(pat)}B, patchOffset=+{spec.patch_offset}, payload={len(spec.patch_bytes)}B)"
    )

    with open(game_asm_path, "rb") as f:
        pe_data = f.read()

    actual_sha256 = hashlib.sha256(pe_data).hexdigest().lower()
    if actual_sha256 != EXPECTED_SHA256:
        print(
            f"FAIL: SHA-256 mismatch!\n  expected: {EXPECTED_SHA256}\n  actual:   {actual_sha256}",
            file=sys.stderr,
        )
        return 1
    print(f"[PASS] GameAssembly.dll SHA-256 verified (unmodified): {actual_sha256}")

    sec_va, sec_vsize, sec_rptr, sec_rsize, sec_chars = parse_pe_section(pe_data, spec.section_name)
    if (sec_chars & 0x20000000) == 0:
        print(f"FAIL: section {spec.section_name!r} is not executable (0x{sec_chars:x})", file=sys.stderr)
        return 1

    scan_size = min(sec_vsize, sec_rsize) if sec_vsize > 0 else sec_rsize
    il2cpp_bytes = pe_data[sec_rptr : sec_rptr + scan_size]
    print(
        f"[INFO] {spec.section_name} section: VA=0x{sec_va:x}, VirtualSize=0x{sec_vsize:x}, "
        f"RawPtr=0x{sec_rptr:x}, RawSize=0x{sec_rsize:x}, ScanSize=0x{len(il2cpp_bytes):x}"
    )

    # 1. Pre-patch uniqueness inside 'il2cpp' section
    sec_matches = scan_aob(il2cpp_bytes, pat)
    if len(sec_matches) != 1:
        print(
            f"FAIL: expected 1 AOB match in '{spec.section_name}', got {len(sec_matches)}",
            file=sys.stderr,
        )
        return 1

    actual_rva = sec_va + sec_matches[0]
    if actual_rva != EXPECTED_AOB_RVA:
        print(
            f"FAIL: AOB RVA mismatch: expected 0x{EXPECTED_AOB_RVA:x}, got 0x{actual_rva:x}",
            file=sys.stderr,
        )
        return 1

    # 2. Pre-patch uniqueness across ENTIRE GameAssembly.dll
    full_matches = scan_aob(pe_data, pat)
    if len(full_matches) != 1:
        print(
            f"FAIL: expected 1 AOB match across entire GameAssembly.dll, got {len(full_matches)}",
            file=sys.stderr,
        )
        return 1
    expected_file_off = sec_rptr + sec_matches[0]
    if full_matches[0] != expected_file_off:
        print(
            f"FAIL: file offset mismatch: expected 0x{expected_file_off:x}, got 0x{full_matches[0]:x}",
            file=sys.stderr,
        )
        return 1

    # 3. Verify origBytes at RVA 0x00B0E1CC (+34)
    patch_in_sec = sec_matches[0] + spec.patch_offset
    actual_patch_rva = actual_rva + spec.patch_offset
    if actual_patch_rva != EXPECTED_PATCH_RVA:
        print(
            f"FAIL: patch RVA mismatch: expected 0x{EXPECTED_PATCH_RVA:x}, got 0x{actual_patch_rva:x}",
            file=sys.stderr,
        )
        return 1

    actual_orig = il2cpp_bytes[patch_in_sec : patch_in_sec + len(spec.orig_bytes)]
    if actual_orig != spec.orig_bytes:
        print(
            f"FAIL: origBytes mismatch at RVA 0x{actual_patch_rva:x}: "
            f"expected {spec.orig_bytes.hex(' ')}, got {actual_orig.hex(' ')}",
            file=sys.stderr,
        )
        return 1

    print(
        f"[PASS] Pre-patch unique match (il2cpp=1, full_dll=1) at RVA 0x{actual_rva:x}; "
        f"origBytes (17B) verified at RVA 0x{actual_patch_rva:x}"
    )

    # 4. Simulated in-memory patch & post-patch uniqueness across both il2cpp and full binary
    patched_il2cpp = bytearray(il2cpp_bytes)
    patched_il2cpp[patch_in_sec : patch_in_sec + len(spec.patch_bytes)] = spec.patch_bytes

    patched_pe = bytearray(pe_data)
    patch_in_file = expected_file_off + spec.patch_offset
    patched_pe[patch_in_file : patch_in_file + len(spec.patch_bytes)] = spec.patch_bytes

    post_sec_matches = scan_aob(patched_il2cpp, pat)
    if len(post_sec_matches) != 1 or sec_va + post_sec_matches[0] != EXPECTED_AOB_RVA:
        print(
            f"FAIL: post-patch il2cpp match check failed: matches={post_sec_matches}",
            file=sys.stderr,
        )
        return 1

    post_full_matches = scan_aob(patched_pe, pat)
    if len(post_full_matches) != 1 or post_full_matches[0] != expected_file_off:
        print(
            f"FAIL: post-patch full-DLL match check failed: matches={post_full_matches}",
            file=sys.stderr,
        )
        return 1

    actual_patched = bytes(patched_il2cpp[patch_in_sec : patch_in_sec + len(spec.patch_bytes)])
    if actual_patched != spec.patch_bytes:
        print("FAIL: post-patch bytes mismatch in simulated buffer", file=sys.stderr)
        return 1

    print(
        f"[PASS] Post-patch wildcard AOB remains unique (il2cpp=1, full_dll=1) at RVA 0x{EXPECTED_AOB_RVA:x}; "
        f"patchBytes (17B) confirmed at RVA 0x{EXPECTED_PATCH_RVA:x}"
    )
    print("ALL REALM OF INK GameAssembly.dll AOB VERIFICATION CHECKS PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
