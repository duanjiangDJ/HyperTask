# HyperTask 开发与发布工作流 / Development & Release Workflow

本项目采用 **本地迭代提交** 与 **按需统一发布** 两阶段工作流。

## 阶段一：日常修 Bug 与优化（默认）

1. 定位问题并修复代码。
2. 运行本地验证门禁（编译 Release、跑全部单元测试、校验 Win7 SP1+ 静态导入表与体积）：
   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts/verify.ps1
   ```
   如需校验 32 位构建：`-Arch x86`。
3. 实机核验修复效果与 CPU / 内存占用。
4. 仅做本地 `git commit` 纳入版本管理。

> **阶段一约定**：不修改 `assets/hypertask.rc` 与 `assets/hypertask.manifest` 版本号，不修改 `CHANGELOG.md`，不打 tag，不推送到 GitHub。

## 阶段二：按需发布（仅在确认可发布后执行）

1. 查看自上个版本以来的全部本地提交：
   ```powershell
   git log "$(git describe --tags --abbrev=0)..HEAD" --oneline
   ```
2. 更新 `CHANGELOG.md`（中英双语），补全该版本的更新说明。
3. 同步版本号、校验并推送（脚本会自动检测 Windows 系统 HTTPS 代理）：
   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts/release.ps1 -Version X.Y.Z -Bump
   git add assets/hypertask.rc assets/hypertask.manifest src/core/app_version.hpp CHANGELOG.md
   git commit -m "chore(release): prepare vX.Y.Z"
   powershell -ExecutionPolicy Bypass -File scripts/release.ps1 -Version X.Y.Z -Push
   ```
4. 确认 GitHub Actions 三架构（`win-x64` / `win-x86` / `win-arm64`）与 Release 页面资产上线。

## 更新日志写作规范

参考 `deepseek-ai/deepseek-harness` 等人工维护项目的 Release 风格，保持简洁直白、面向用户：

- 顶部提供中英跳转链接：`[中文](#cn-vX.Y.Z) | [English](#en-vX.Y.Z)`。
- 中文使用 `<h3 id="cn-vX.Y.Z">新增功能</h3>`、`### 体验优化`、`### 问题修复`、`### 其他变更`；英文使用 `<h3 id="en-vX.Y.Z">New Features</h3>`、`### Improvements`、`### Bug Fixes`、`### Other Changes`（仅保留有内容的分类）。
- 每条一句平实的完整话，直接说明对用户有什么变化；不要使用加粗前缀列表（`- **标题**：...`）、内部函数/结构体/编译参数名、破折号或“极致”“全面”“全链路”“彻底”“无缝”等夸大措辞。
- 更新说明正文放在最前，文末由 `scripts/extract_release_notes.py` 自动追加精简的下载说明表、折叠版 SHA-256 与 `Full Changelog` 对比链接。

---

## Phase 1: Bug-Fix & Optimization Loop (Default)

1. Diagnose and fix the issue.
2. Run local verification (Release build + all unit tests + Win7 SP1+ PE import gate + size report):
   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts/verify.ps1
   ```
3. Verify behavior, CPU, and RAM locally.
4. Commit locally on `main` only.

> Do **not** bump `assets/hypertask.rc` or `assets/hypertask.manifest`, edit `CHANGELOG.md`, tag, or push during Phase 1.

## Phase 2: On-Demand Release (Only When Approved)

1. Inspect unreleased commits since the latest tag (`git log <last-tag>..HEAD --oneline`).
2. Add the bilingual entry to `CHANGELOG.md`.
3. Bump version metadata, verify, commit, and push tag via `scripts/release.ps1 -Version X.Y.Z -Bump` then `-Push` (auto-reads Windows system HTTPS proxy).
4. Verify all 3 CI architectures (`win-x64`, `win-x86`, `win-arm64`) and the live GitHub Release.

## Release Note Style

Follow plain, user-facing release notes modeled after human-maintained projects like `deepseek-ai/deepseek-harness`:

- Start with `[中文](#cn-vX.Y.Z) | [English](#en-vX.Y.Z)`.
- Group items under `<h3 id="cn-vX.Y.Z">新增功能</h3>` / `### 体验优化` / `### 问题修复` / `### 其他变更` and `<h3 id="en-vX.Y.Z">New Features</h3>` / `### Improvements` / `### Bug Fixes` / `### Other Changes` (omit empty sections).
- Write one plain sentence per bullet focused on user-visible behavior. Avoid bold inline-header bullets, internal API/struct/compiler flag names, em dashes, and hype words.
- Keep notes first; `scripts/extract_release_notes.py` appends a compact Downloads table, collapsible SHA-256 block, and `Full Changelog` link.
