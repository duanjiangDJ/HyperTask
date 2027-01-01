# Code signing policy

**Status: preparing to apply.** HyperTask v1.6.0 is unsigned on x64, x86, and ARM64. SignPath Foundation has not approved the project. A matching SHA-256 checksum verifies the download against the release manifest. It does not identify the publisher.

## Proposed signing process

If approved, the project will use the following service and certificate:

> Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

Only HyperTask executables built from this repository by [GitHub Actions](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml) will be eligible. Each signing request requires manual approval. The approver will check the source revision, build workflow, product name, and version for all architectures. Release checksums will be generated after signature verification.

## Team

| Role | Member | Responsibility |
| --- | --- | --- |
| Committer (author) | [@duanjiangDJ](https://github.com/duanjiangDJ) | Maintains the source and build scripts. |
| Reviewer | [@duanjiangDJ](https://github.com/duanjiangDJ) | Reviews changes from external contributors before merging. |
| Approver | [@duanjiangDJ](https://github.com/duanjiangDJ) | Reviews and manually approves each signing request. |

One maintainer holds all three roles. Team members must use multi-factor authentication for GitHub and SignPath access.

## Privacy policy

The [HyperTask privacy policy](PRIVACY.md) describes local monitoring, automatic updates, and online searches.

## 中文说明

HyperTask 正在准备申请 SignPath Foundation 的代码签名服务，尚未获批。v1.6.0 的三个架构均未签名。SHA-256 校验值可用于核对下载文件，无法证明发布者身份。

[@duanjiangDJ](https://github.com/duanjiangDJ) 负责提交代码、合并前审查外部贡献，并将在获批后逐次人工审批签名请求。团队成员访问 GitHub 和 SignPath 时须使用多因素认证。

获批后，仅对本仓库通过 GitHub Actions 构建的 HyperTask 可执行文件申请签名。审批时核对源码提交、构建流程、各架构的产品名称和版本。验证签名后再生成发布校验值。数据处理方式见[隐私政策](PRIVACY.md#中文说明)。
