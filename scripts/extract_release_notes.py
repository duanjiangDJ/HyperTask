#!/usr/bin/env python3
"""Extract a version section from CHANGELOG.md and append bilingual Release Files guide + SHA256SUMS."""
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


def build_files_guide(tag: str) -> str:
    vtag = tag if tag.startswith(("v", "V")) else f"v{tag}"
    return (
        "### 发布文件说明 / Release Files\n\n"
        "| 文件名 / File | 架构 / Arch | 说明 / Description |\n"
        "| --- | :---: | --- |\n"
        f"| `HyperTask-{vtag}-win-x64.exe` | **Windows x64** (64位 Intel / AMD) | "
        "64 位绿色单文件版，兼容 **Windows 7 SP1 / 8 / 8.1 / 10 / 11 (x64)**，仅依赖 8 个系统原生 DLL，无需安装任何运行库或补丁。<br>"
        "Standalone 64-bit single-file executable for **Windows 7 SP1 – 11 (x64)** Intel/AMD PCs. Zero external DLLs or UCRT updates required. |\n"
        f"| `HyperTask-{vtag}-win-x86.exe` | **Windows x86** (32位通用兼容版) | "
        "原生 32 位绿色单文件版（SSE2 通用指令集 + 系统原生 `msvcrt.dll`），兼容 **Windows 7 SP1 / 8 / 8.1 / 10 / 11 32位及 64位**老旧与轻量设备。<br>"
        "Native 32-bit standalone executable (SSE2 baseline + inbox `msvcrt.dll`) for **Windows 7 SP1 – 11 (32-bit & 64-bit)** machines. |\n"
        f"| `HyperTask-{vtag}-win-arm64.exe` | **Windows ARM64** (Snapdragon / Apple Silicon 虚拟机等) | "
        "原生 ARM64 绿色单文件版（含 NEON SIMD 与 GPU 硬件加速），专为 Windows 11 ARM64 打造。<br>"
        "Native ARM64 single-file executable (with NEON SIMD & GPU acceleration) built for Windows 11 on ARM. |\n"
        "| `SHA256SUMS.txt` | **Checksum** | "
        "上述全部 3 个可执行文件的 SHA-256 完整性校验值，用于验证下载未被篡改。<br>"
        "SHA-256 integrity checksums for verifying all 3 downloaded binaries. |"
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", required=True, help="Release tag or version (e.g. v1.3.0 or 1.3.0)")
    parser.add_argument("--changelog", default="CHANGELOG.md")
    parser.add_argument("--sha256", default="")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    changelog_text = Path(args.changelog).read_text(encoding="utf-8")
    body = extract_section(changelog_text, args.version)

    parts = [build_files_guide(args.version), body]
    if args.sha256 and Path(args.sha256).is_file():
        sums = Path(args.sha256).read_text(encoding="utf-8").strip()
        if sums:
            parts.append("### SHA-256 校验和 / Checksums\n\n```text\n" + sums + "\n```")

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n\n".join(parts) + "\n", encoding="utf-8")
    print(f"Wrote bilingual release notes for {args.version} -> {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
