#!/usr/bin/env python3
"""
Ternary Hardware Module Sync Tool (KiCad 10)
===========================================
管理 hardware/_libs/modules/ 中的标准母版核心子图，确保各板卡工程 100% 自包含、零跨工程污染。

常用命令：
  # 查看所有可用母版模块及其依赖关系
  python3 hardware/_libs/scripts/sync_module.py list

  # 初始化新板目录（自动建 sheets/、空 doc/ 和 design-block-lib-table）
  python3 hardware/_libs/scripts/sync_module.py init Full_Adder

  # 将母版模块（含递归依赖）拉入目标板卡的 sheets/
  python3 hardware/_libs/scripts/sync_module.py pull Full_Adder Half_Adder_Core

  # 强制更新目标板卡的本地子图（覆盖已有文件）
  python3 hardware/_libs/scripts/sync_module.py pull Full_Adder T_Mux_Core --force

  # 将某块板卡验证好的 *_Core.kicad_sch 洗净实例并发布回 _libs/modules/
  python3 hardware/_libs/scripts/sync_module.py publish Full_Adder
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
LIBS_DIR = SCRIPT_DIR.parent
HARDWARE_DIR = LIBS_DIR.parent
MODULES_DIR = LIBS_DIR / "modules"
BLOCKS_DIR = LIBS_DIR / "blocks" / "Ternary.kicad_blocks"

DESIGN_BLOCK_LIB_TABLE = """(design_block_lib_table
  (version 7)
  (lib (name "Ternary")(type "KiCad")(uri "${KIPRJMOD}/../_libs/blocks/Ternary.kicad_blocks")(options "")(descr "Ternary Computer reusable design blocks"))
)
"""


def find_matching_paren(text: str, open_idx: int) -> int:
    """Return the index of the ')' matching '(' at open_idx, respecting strings."""
    assert text[open_idx] == "(", f"Expected '(' at {open_idx}"
    depth = 0
    in_string = False
    escape = False
    i = open_idx
    n = len(text)
    while i < n:
        ch = text[i]
        if in_string:
            if escape:
                escape = False
            elif ch == "\\":
                escape = True
            elif ch == '"':
                in_string = False
        else:
            if ch == '"':
                in_string = True
            elif ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
                if depth == 0:
                    return i
        i += 1
    raise ValueError(f"Unmatched '(' starting at index {open_idx}")


def find_blocks(text: str, keyword: str) -> list[tuple[int, int]]:
    """Find all (keyword ...) spans in S-expression text (outside string literals)."""
    spans: list[tuple[int, int]] = []
    prefix = f"({keyword}"
    plen = len(prefix)
    in_string = False
    escape = False
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if in_string:
            if escape:
                escape = False
            elif ch == "\\":
                escape = True
            elif ch == '"':
                in_string = False
            i += 1
            continue
        if ch == '"':
            in_string = True
            i += 1
            continue
        if ch == "(" and text.startswith(prefix, i):
            after = i + plen
            if after < n and text[after] in (" ", "\t", "\r", "\n", ")"):
                end = find_matching_paren(text, i)
                spans.append((i, end + 1))
                i = end + 1
                continue
        i += 1
    return spans


def clean_instances(
    sch_text: str,
    keep_project: str | None = None,
    rename_project_to: str | None = None,
) -> str:
    """
    Strip or filter (instances ...) blocks inside a KiCad schematic.
    - If keep_project is None: remove every (instances ...) block completely (clean master module).
    - If keep_project is set: keep only (project "<keep_project>" ...) inside each (instances ...),
      optionally renaming the project name to rename_project_to.
    """
    spans = find_blocks(sch_text, "instances")
    if not spans:
        return sch_text

    out: list[str] = []
    cursor = 0
    for start, end in spans:
        block = sch_text[start:end]
        if keep_project is None:
            # Remove the whole line(s) occupied by (instances ...) cleanly
            line_start = sch_text.rfind("\n", cursor, start)
            if line_start != -1 and sch_text[line_start + 1 : start].strip() == "":
                out.append(sch_text[cursor:line_start])
            else:
                out.append(sch_text[cursor:start])
            cursor = end
        else:
            out.append(sch_text[cursor:start])
            proj_spans = find_blocks(block, "project")
            kept_chunks: list[str] = []
            # Detect indentation of (instances ...)
            line_start = sch_text.rfind("\n", 0, start)
            base_indent = sch_text[line_start + 1 : start] if line_start != -1 else "\t\t"
            inner_indent = base_indent + "\t"
            for ps, pe in proj_spans:
                pblock = block[ps:pe]
                m = re.match(r'\(project\s+"([^"]*)"', pblock)
                if m and m.group(1) == keep_project:
                    if rename_project_to is not None:
                        pblock = re.sub(
                            r'^\(project\s+"[^"]*"',
                            f'(project "{rename_project_to}"',
                            pblock,
                            count=1,
                        )
                    kept_chunks.append(f"{inner_indent}{pblock}")
            if kept_chunks:
                rebuilt = "(instances\n" + "\n".join(kept_chunks) + f"\n{base_indent})"
                out.append(rebuilt)
            else:
                # No matching project entry; drop empty (instances) block cleanly
                if out and out[-1].endswith(base_indent):
                    trimmed = out[-1][: -len(base_indent)]
                    if trimmed.endswith("\n"):
                        trimmed = trimmed[:-1]
                    out[-1] = trimmed
            cursor = end
    out.append(sch_text[cursor:])
    return "".join(out)


def extract_sheetfiles(sch_text: str) -> list[str]:
    """Return list of Sheetfile property values referenced in a schematic."""
    return re.findall(r'\(property\s+"Sheetfile"\s+"([^"]*)"', sch_text)


def normalize_module_name(name: str) -> str:
    return name[:-10] if name.endswith(".kicad_sch") else name


def resolve_dependencies(module_names: list[str]) -> list[str]:
    """Recursively resolve sub-sheet dependencies inside hardware/_libs/modules/."""
    ordered: list[str] = []
    visited: set[str] = set()

    def visit(raw_name: str) -> None:
        name = normalize_module_name(raw_name)
        if name in visited:
            return
        mod_path = MODULES_DIR / f"{name}.kicad_sch"
        if not mod_path.exists():
            raise FileNotFoundError(
                f"Module '{name}' not found in {MODULES_DIR} (expected {mod_path.name})"
            )
        visited.add(name)
        text = mod_path.read_text(encoding="utf-8")
        for sf in extract_sheetfiles(text):
            dep = Path(sf).name
            visit(dep)
        ordered.append(name)

    for m in module_names:
        visit(m)
    return ordered


def cmd_list(_args: argparse.Namespace) -> int:
    if not MODULES_DIR.exists():
        print(f"Modules directory does not exist: {MODULES_DIR}")
        return 1
    files = sorted(MODULES_DIR.glob("*.kicad_sch"))
    if not files:
        print("No modules in hardware/_libs/modules/.")
        return 0
    print(f"Available master modules in {MODULES_DIR.relative_to(HARDWARE_DIR.parent)}:")
    for f in files:
        deps = sorted({Path(s).name for s in extract_sheetfiles(f.read_text(encoding="utf-8"))})
        dep_str = f"  -> depends on: {', '.join(deps)}" if deps else "  (atomic / no sub-sheets)"
        print(f"  - {f.stem}{dep_str}")
    return 0


def cmd_init(args: argparse.Namespace) -> int:
    board_dir = HARDWARE_DIR / args.board
    sheets_dir = board_dir / "sheets"
    doc_dir = board_dir / "doc"
    sheets_dir.mkdir(parents=True, exist_ok=True)
    doc_dir.mkdir(parents=True, exist_ok=True)

    dblt = board_dir / "design-block-lib-table"
    if not dblt.exists():
        dblt.write_text(DESIGN_BLOCK_LIB_TABLE, encoding="utf-8")
        print(f"Created {dblt.relative_to(HARDWARE_DIR.parent)}")
    print(f"Initialized board workspace: {board_dir.relative_to(HARDWARE_DIR.parent)} (with sheets/ and empty doc/)")
    return 0


def cmd_pull(args: argparse.Namespace) -> int:
    board_dir = HARDWARE_DIR / args.board
    if not board_dir.exists():
        print(f"Board directory '{board_dir}' does not exist. Run `init {args.board}` first.")
        return 1
    sheets_dir = board_dir / "sheets"
    sheets_dir.mkdir(parents=True, exist_ok=True)

    try:
        modules = resolve_dependencies(args.modules)
    except FileNotFoundError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1

    for mod in modules:
        src = MODULES_DIR / f"{mod}.kicad_sch"
        dst = sheets_dir / f"{mod}.kicad_sch"
        if dst.exists() and not args.force:
            print(f"  [skip] {dst.relative_to(HARDWARE_DIR.parent)} already exists (use --force to overwrite)")
            continue
        dst.write_text(src.read_text(encoding="utf-8"), encoding="utf-8")
        print(f"  [copy] {src.name} -> {dst.relative_to(HARDWARE_DIR.parent)}")
    return 0


def cmd_publish(args: argparse.Namespace) -> int:
    board_dir = HARDWARE_DIR / args.board
    if args.core_file:
        src = Path(args.core_file)
        if not src.is_absolute():
            src = board_dir / "sheets" / args.core_file
    else:
        src = board_dir / "sheets" / f"{args.board}_Core.kicad_sch"

    if not src.exists():
        print(f"Error: Core schematic not found at {src}", file=sys.stderr)
        return 1

    text = src.read_text(encoding="utf-8")
    for sf in extract_sheetfiles(text):
        if ".." in Path(sf).parts:
            print(
                f"Error: Refusing to publish '{src.name}' because it contains cross-project path '{sf}'.",
                file=sys.stderr,
            )
            return 1

    # Normalize any subdirectory prefix inside Sheetfile to flat same-folder filename
    cleaned = re.sub(
        r'(\(property\s+"Sheetfile"\s+")([^"]+)(")',
        lambda m: f'{m.group(1)}{Path(m.group(2)).name}{m.group(3)}',
        text,
    )
    cleaned = clean_instances(cleaned, keep_project=None)

    MODULES_DIR.mkdir(parents=True, exist_ok=True)
    dst = MODULES_DIR / src.name
    dst.write_text(cleaned, encoding="utf-8")
    print(f"Published clean master module: {dst.relative_to(HARDWARE_DIR.parent)} ({len(cleaned):,} bytes)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Ternary KiCad reusable module sync tool")
    sub = parser.add_subparsers(dest="command", required=True)

    p_list = sub.add_parser("list", help="List available master modules and dependencies")
    p_list.set_defaults(func=cmd_list)

    p_init = sub.add_parser("init", help="Initialize a new board folder (sheets/, empty doc/, design-block-lib-table)")
    p_init.add_argument("board", help="Board name, e.g. Full_Adder")
    p_init.set_defaults(func=cmd_init)

    p_pull = sub.add_parser("pull", help="Copy module(s) and their recursive dependencies into a board's sheets/")
    p_pull.add_argument("board", help="Target board folder under hardware/")
    p_pull.add_argument("modules", nargs="+", help="Module name(s), e.g. T_Mux_Core or Half_Adder_Core")
    p_pull.add_argument("--force", action="store_true", help="Overwrite existing local sheet files")
    p_pull.set_defaults(func=cmd_pull)

    p_pub = sub.add_parser("publish", help="Strip project instances from a board's *_Core.kicad_sch and publish to _libs/modules/")
    p_pub.add_argument("board", help="Source board folder under hardware/")
    p_pub.add_argument("core_file", nargs="?", help="Optional core filename inside sheets/ (default: <Board>_Core.kicad_sch)")
    p_pub.set_defaults(func=cmd_publish)

    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
