# Death Stranding 2 VR · 项目文档

[English](README.md) · [Português](README.pt-BR.md) · [Español](README.es.md) · **简体中文** · [日本語](README.ja.md)

[项目首页](../README.zh-CN.md) · [路线图](ROADMAP.zh-CN.md) · [Player 使用指南](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md)

**请先核对版本。** Player 使用指南可能介绍了更新的测试版。请以 ZIP 内的说明和该版本发布说明链接的源码提交为准。

## 首次参与

使用 CMake 和 C++20 编译器试试[转向练习](DEVELOPMENT.md#first-ten-minutes)，无需游戏或头显。不想编译也可以提交测试结果或改进说明。下方的技术指南主要使用英语。

| 目标 | 从这里开始 |
| --- | --- |
| <img src="images/test.svg" width="22" height="22" alt="" align="center"> **反馈测试结果或想法** | [兼容性](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · [报告错误](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [功能建议](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **查找代码** | [源码结构](BUILD.md#source-map) · [架构](ARCHITECTURE.md) |
| <img src="images/play.svg" width="22" height="22" alt="" align="center"> **调整手势** | [追踪输入流程](ARCHITECTURE.md#follow-a-gesture) · [核对操作说明](LIVE.md#control-table) |
| <img src="images/feedback.svg" width="22" height="22" alt="" align="center"> **修改文字** | [界面文件](ARCHITECTURE.md#interface-text-and-settings) · [Player 检查清单](../.agents/skills/ds2-vr-player/SKILL.md) · [文档检查](DEVELOPMENT.md#documentation-changes) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **在 Windows 上构建** | [准备环境](BUILD.md#full-development-build) · [选择测试](BUILD.md#choosing-a-check) · [制作安装包](BUILD.md#package-the-player) |
| <img src="images/roadmap.svg" width="22" height="22" alt="" align="center"> **准备拉取请求** | [贡献指南](../CONTRIBUTING.md) · [功能演示](../CONTRIBUTING.md#show-the-feature-in-action) · [可选技能](DEVELOPMENT.md#optional-skills) · [PR 模板](../.github/pull_request_template.md) |

## 哪些文档会影响构建和打包？

- [操作对照表](LIVE.md#editing-the-guide)同时用于 VR 面板和 Player。保留各行名称，并核对葡萄牙语译文和插图。
- ZIP 中包含[英文](player/README.txt)和[葡萄牙文](player/LEIA-ME.txt)指南。[打包工具](../tools/player_package.py)会填入版本和校验值。请查看[两份指南的测试](../tools/tests/test_player_package.py)。
- [挂钩映射表](hooks/1.10.89.0.md)对应 [game.toml](../game.toml) 中的游戏版本。检查工具会读取该表，核对它与代码是否一致。

开始游戏前请[备份存档](SAVES.md)。公开报告问题时，请勿附上个人信息、日志、录屏或存档。涉及敏感信息时，请参阅[安全指南](../SECURITY.md)。
