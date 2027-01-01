#!/usr/bin/env python3
"""Extract a version section from CHANGELOG.md and format human-readable GitHub Release notes."""
import argparse
import re
import sys
from pathlib import Path

REPO_URL = "https://github.com/duanjiangDJ/HyperTask"


def extract_section_and_prev(changelog_text: str, version: str) -> tuple[str, str]:
    clean_ver = version.lstrip("vV")
    headings = list(re.finditer(r"^##\s+\[?v?([0-9][^\s\]]*)\]?[^\n]*\n", changelog_text, re.MULTILINE))
    for i, m in enumerate(headings):
        if m.group(1) == clean_ver:
            start = m.end()
            end = headings[i + 1].start() if i + 1 < len(headings) else len(changelog_text)
            prev_ver = headings[i + 1].group(1) if i + 1 < len(headings) else ""
            return changelog_text[start:end].strip(), prev_ver
    raise ValueError(f"Version '{clean_ver}' section not found in CHANGELOG.md")


def describe_asset(filename: str) -> tuple[str, str] | None:
    lower = filename.lower()
    if lower.endswith("-win-x64.exe"):
        return ("Windows x64 (Win7 SP1+)", "64 位单文件版本 / Standalone 64-bit binary")
    if lower.endswith("-win-x86.exe"):
        return ("Windows x86 (Win7 SP1+)", "32 位单文件版本 / Standalone 32-bit binary")
    if lower.endswith("-win-arm64.exe"):
        return ("Windows ARM64 (Win11)", "ARM64 单文件版本 / Standalone ARM64 binary")
    if lower.endswith("-win64-portable.zip"):
        return ("Windows x64 ZIP", "便携压缩包（旧版） / Portable archive (legacy)")
    if lower == "hypertask.exe":
        return ("Windows x64", "64 位单文件版本 / Standalone 64-bit binary")
    if lower == "sha256sums.txt":
        return ("Checksum", "SHA-256 校验文件 / File checksums")
    return None


def parse_sha256_filenames(sums_text: str) -> list[str]:
    names: list[str] = []
    for line in sums_text.splitlines():
        line = line.strip()
        if not line:
            continue
        parts = line.split(None, 1)
        if len(parts) == 2:
            name = parts[1].lstrip("*").strip()
            if name and name not in names:
                names.append(name)
    return names


def build_downloads_table(tag: str, asset_names: list[str]) -> str:
    vtag = tag if tag.startswith(("v", "V")) else f"v{tag}"
    if not asset_names:
        asset_names = [
            f"HyperTask-{vtag}-win-x64.exe",
            f"HyperTask-{vtag}-win-x86.exe",
            f"HyperTask-{vtag}-win-arm64.exe",
            "SHA256SUMS.txt",
        ]
    elif "SHA256SUMS.txt" not in asset_names:
        asset_names = [*asset_names, "SHA256SUMS.txt"]

    rows = [
        "### 下载说明 / Downloads",
        "",
        "| 文件 / File | 平台 / Platform | 说明 / Notes |",
        "| --- | --- | --- |",
    ]
    for name in asset_names:
        info = describe_asset(name)
        if info is None:
            continue
        platform, note = info
        rows.append(f"| `{name}` | {platform} | {note} |")
    return "\n".join(rows)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", required=True, help="Release tag or version (e.g. v1.5.0 or 1.5.0)")
    parser.add_argument("--changelog", default="CHANGELOG.md")
    parser.add_argument("--sha256", default="")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    changelog_text = Path(args.changelog).read_text(encoding="utf-8")
    body, prev_ver = extract_section_and_prev(changelog_text, args.version)

    sums_text = ""
    asset_names: list[str] = []
    if args.sha256 and Path(args.sha256).is_file():
        sums_text = Path(args.sha256).read_text(encoding="utf-8").strip()
        asset_names = parse_sha256_filenames(sums_text)

    parts = [body, build_downloads_table(args.version, asset_names)]
    if sums_text:
        parts.append("<details><summary>SHA-256</summary>\n\n```text\n" + sums_text + "\n```\n\n</details>")

    vtag = args.version if args.version.startswith(("v", "V")) else f"v{args.version}"
    if prev_ver:
        parts.append(f"Full Changelog: {REPO_URL}/compare/v{prev_ver}...{vtag}")

    parts.append(f"[Code signing policy]({REPO_URL}/blob/main/CODE_SIGNING.md)")

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n\n".join(parts) + "\n", encoding="utf-8")
    print(f"Wrote release notes for {args.version} -> {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
