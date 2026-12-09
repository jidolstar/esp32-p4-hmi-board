"""manifest에 적힌 자산 파일을 firmware에 넣을 C 상수 배열과 header로 생성한다.

SD 카드 없이도 쓸 자산(예: 사용자 글꼴 BIN)을 Flash rodata에 둔다. manifest의 크기와
CRC32를 원본 파일과 대조하므로 manifest와 다른 파일은 생성 단계에서 거부한다.

    python tools/assets/embed/embed_manifest_files.py \
        --manifest <owner>/generated/user_font_manifest.json --root <owner> \
        --output <owner>/generated/fonts/embedded_user_fonts.c \
        --symbol <prefix>_embedded_user_fonts --max-total-bytes 1048576 [--check]

출력은 `--output`의 .c와 같은 이름의 .h 두 파일이다. 항목 형식은
modules/ui/include/hmi/ui/embedded_file.h의 hmi_ui_embedded_file_t다.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import zlib
from dataclasses import dataclass
from pathlib import Path, PurePosixPath

GENERATOR = "tools/assets/embed/embed_manifest_files.py"
_SYMBOL = re.compile(r"[a-z_][a-z0-9_]*")
_VALUES_PER_LINE = 24


class EmbedError(ValueError):
    pass


@dataclass(frozen=True)
class EmbeddedFile:
    relative_path: str
    data: bytes


def _parse_crc(value: object, label: str) -> int:
    if isinstance(value, int) and not isinstance(value, bool):
        crc = value
    elif isinstance(value, str) and re.fullmatch(r"0x[0-9A-Fa-f]{1,8}", value):
        crc = int(value, 16)
    else:
        raise EmbedError(f"{label}.crc32 must be an integer or 0x hex string")
    if not 0 <= crc <= 0xFFFFFFFF:
        raise EmbedError(f"{label}.crc32 is out of range")
    return crc


def _resolve_under(root: Path, relative: object, label: str) -> tuple[str, Path]:
    if not isinstance(relative, str) or not relative or "\\" in relative:
        raise EmbedError(f"{label}.path must be a non-empty POSIX relative path")
    posix = PurePosixPath(relative)
    if posix.is_absolute() or ".." in posix.parts or posix.as_posix() != relative:
        raise EmbedError(f"{label}.path must stay under the root: {relative}")
    candidate = (root / relative).resolve()
    try:
        candidate.relative_to(root)
    except ValueError as error:
        raise EmbedError(f"{label}.path escapes the root: {relative}") from error
    if '"' in relative or "?" in relative:
        raise EmbedError(f"{label}.path has characters unsafe for a C string")
    return relative, candidate


def load_files(manifest_path: Path, root: Path, max_total_bytes: int) -> list[EmbeddedFile]:
    if max_total_bytes <= 0:
        raise EmbedError("max total bytes must be positive")
    root = root.resolve()
    raw = json.loads(manifest_path.read_text(encoding="utf-8"))
    if not isinstance(raw, dict) or not isinstance(raw.get("assets"), list):
        raise EmbedError("manifest must be an object with an assets list")
    if not raw["assets"]:
        raise EmbedError("manifest has no assets")
    files: list[EmbeddedFile] = []
    seen: set[str] = set()
    total = 0
    for index, asset in enumerate(raw["assets"]):
        label = f"assets[{index}]"
        if not isinstance(asset, dict):
            raise EmbedError(f"{label} must be an object")
        relative, source = _resolve_under(root, asset.get("path"), label)
        if relative in seen:
            raise EmbedError(f"{label}.path is duplicated: {relative}")
        seen.add(relative)
        expected_size = asset.get("bytes")
        if not isinstance(expected_size, int) or isinstance(expected_size, bool) or expected_size <= 0:
            raise EmbedError(f"{label}.bytes must be a positive integer")
        expected_crc = _parse_crc(asset.get("crc32"), label)
        try:
            data = source.read_bytes()
        except FileNotFoundError as error:
            raise EmbedError(f"{label} file is missing: {relative}") from error
        if len(data) != expected_size:
            raise EmbedError(f"{label} size differs from the manifest: {relative}")
        if zlib.crc32(data) & 0xFFFFFFFF != expected_crc:
            raise EmbedError(f"{label} CRC32 differs from the manifest: {relative}")
        total += len(data)
        if total > max_total_bytes:
            raise EmbedError("embedded files exceed the total byte budget")
        files.append(EmbeddedFile(relative, data))
    return files


def manifest_digest(files: list[EmbeddedFile]) -> int:
    """manifest 순서대로 각 파일의 (크기, CRC32)를 FNV-1a 32-bit로 요약한다.

    hmi::ui::font_manifest_digest와 같은 식이다. firmware build가 manifest와 내장 표가
    같은 생성 결과인지 static_assert로 대조한다.
    """
    value = 2166136261
    for item in files:
        for word in (len(item.data), zlib.crc32(item.data) & 0xFFFFFFFF):
            value = ((value ^ word) * 16777619) & 0xFFFFFFFF
    return value


def _array_lines(data: bytes) -> list[str]:
    lines = []
    for offset in range(0, len(data), _VALUES_PER_LINE):
        chunk = data[offset : offset + _VALUES_PER_LINE]
        lines.append("  " + ",".join(str(value) for value in chunk) + ",")
    return lines


def render(files: list[EmbeddedFile], symbol: str, header_name: str) -> tuple[str, str]:
    if not _SYMBOL.fullmatch(symbol):
        raise EmbedError("symbol must be a lower-case C identifier")
    macro = symbol.upper()
    total = sum(len(item.data) for item in files)
    digest = hashlib.sha256()
    for item in files:
        digest.update(item.relative_path.encode("utf-8") + b"\0" + item.data)
    stamp = [
        f"// Generated by {GENERATOR}. Do not edit.",
        f"// files={len(files)} bytes={total} sha256={digest.hexdigest()}",
    ]
    header = "\n".join(
        stamp
        + [
            "#pragma once",
            "",
            '#include "hmi/ui/embedded_file.h"',
            "",
            f"#define {macro}_COUNT {len(files)}U",
            f"#define {macro}_BYTES {total}U",
            "/* manifest 순서의 (크기, CRC32) FNV-1a 요약값이다(hmi::ui::font_manifest_digest). */",
            f"#define {macro}_DIGEST 0x{manifest_digest(files):08X}U",
            "",
            "#ifdef __cplusplus",
            'extern "C" {',
            "#endif",
            "",
            f"extern const hmi_ui_embedded_file_t {symbol}[{macro}_COUNT];",
            "",
            "#ifdef __cplusplus",
            "}",
            "#endif",
            "",
        ]
    )
    source = stamp + [f'#include "{header_name}"', ""]
    for index, item in enumerate(files):
        source.append(f"/* {item.relative_path} */")
        source.append(f"static const uint8_t {symbol}_{index}[{len(item.data)}U] = {{")
        source.extend(_array_lines(item.data))
        source.extend(["};", ""])
    source.append(f"const hmi_ui_embedded_file_t {symbol}[{macro}_COUNT] = {{")
    for index, item in enumerate(files):
        source.append(f'  {{"{item.relative_path}", {symbol}_{index}, {len(item.data)}U}},')
    source.extend(["};", ""])
    return header, "\n".join(source)


def run(
    manifest: Path,
    root: Path,
    output: Path,
    symbol: str,
    max_total_bytes: int,
    check: bool,
) -> tuple[Path, Path, int, int]:
    if output.suffix != ".c":
        raise EmbedError("output must be a .c file")
    header_path = output.with_suffix(".h")
    files = load_files(manifest, root, max_total_bytes)
    header, source = render(files, symbol, header_path.name)
    if check:
        for path, expected in ((header_path, header), (output, source)):
            try:
                current = path.read_text(encoding="utf-8")
            except FileNotFoundError as error:
                raise EmbedError(f"generated file is missing: {path.name}") from error
            if current != expected:
                raise EmbedError(f"generated file is stale: {path.name}")
    else:
        output.parent.mkdir(parents=True, exist_ok=True)
        header_path.write_text(header, encoding="utf-8", newline="\n")
        output.write_text(source, encoding="utf-8", newline="\n")
    return output, header_path, len(files), sum(len(item.data) for item in files)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True, help="manifest path 기준 폴더")
    parser.add_argument("--output", type=Path, required=True, help="생성할 .c 경로")
    parser.add_argument("--symbol", required=True, help="C 표 이름(소문자 식별자)")
    parser.add_argument("--max-total-bytes", type=int, required=True)
    parser.add_argument("--check", action="store_true", help="생성 결과가 최신인지 확인")
    args = parser.parse_args(argv)
    try:
        output, header, count, total = run(
            args.manifest, args.root, args.output, args.symbol,
            args.max_total_bytes, args.check,
        )
    except (EmbedError, OSError, json.JSONDecodeError) as error:
        parser.error(str(error))
    action = "checked" if args.check else "generated"
    print(f"{action} embedded files: {output.as_posix()} + {header.name} ({count} files, {total} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
