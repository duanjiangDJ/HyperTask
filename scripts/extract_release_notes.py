#!/usr/bin/env python3
"""Extract a version section from CHANGELOG.md and append SHA256SUMS for GitHub Release notes."""
import argparse
import re
import sys
from pathlib import Path


def extract_section(changelog_text: str, version: str) -> str:
    clean_ver = version.lstrip("vV")
    pattern = re.compile(
        rf"^##\s+\[?v?{re.escape(clean_ver)}\]?[^\n]*\n(.*?)(?=^##\s+|\Z)",
        re.MULTILINE | re.DOTALL,
    )
    m = pattern.search(changelog_text)
    if not m:
        raise ValueError(f"Version '{clean_ver}' section not found in CHANGELOG.md")
    return m.group(1).strip()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", required=True, help="Release tag or version (e.g. v1.1.0 or 1.1.0)")
    parser.add_argument("--changelog", default="CHANGELOG.md")
    parser.add_argument("--sha256", default="")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    changelog_text = Path(args.changelog).read_text(encoding="utf-8")
    body = extract_section(changelog_text, args.version)

    parts = [body]
    if args.sha256 and Path(args.sha256).is_file():
        sums = Path(args.sha256).read_text(encoding="utf-8").strip()
        if sums:
            parts.append("### SHA-256 Checksums\n\n```text\n" + sums + "\n```")

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n\n".join(parts) + "\n", encoding="utf-8")
    print(f"Wrote release notes for {args.version} -> {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
