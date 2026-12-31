# ![Death Stranding 2 VR](docs/images/header.svg)

[English](README.md) · [Português](README.pt-BR.md) · [Español](README.es.md) · **简体中文** · [日本語](README.ja.md)

**Alpha 4**　这是 Steam 版《死亡搁浅 2：冥滩之上》的免费非官方 VR 模组。你可以用第一人称视角行走，双手搬运货物，用体感控制器驾驶载具。

Alpha 4 新增了可选的实体弹匣插入操作，并改进了立体显示模式的恢复。辅助装弹仍可使用。此版本仍需在实体头显上测试。

在 Player 中打开 [Controls](docs/LIVE.md#customize-the-controllers)，即可自定义 13 项操作。默认使用 Meta Quest 配置，Valve Index 配置仍在试验阶段。你可以撤销更改、在电脑上单独重置各个配置，也可以通过 JSON 文件分享按键布局。新的映射仍需在实体头显上测试。

在 Player 中打开 **Home → Headset and controllers → Menu button**，即可将 Menu 键与左摇杆按键（L3）或右摇杆按键（R3）的功能互换。保存后重启游戏。默认仍使用左手柄的 Menu 键。

在头显中打开 **Settings → Experimental → Ladder placement**，可试用 **Stabilized** 或 **Head aiming**。默认仍为 **Immersive**。此设置仅影响梯子的放置方式。

帧率计数器变小了，位置也更靠近视野中心。模组会复用纹理，并在自动调整对话选项的画面前检查是否有新的文字采样。我们仍在排查靠近 BT 群和经过高架路段时出现的卡顿。

在 Alpha 2.4 之后的版本中，**VR Controller Compatibility** 默认开启。如果手柄会振动，但按 **B** 关闭指南后主菜单仍无响应，请在 Player 的 **Home → Headset and controllers** 中确认此选项已开启。若有更改，请保存设置并重新启动游戏。

看向左手腕即可体验装备轮盘教程。打开 **Menu → Guide** 即可跳过或重看教程。

**[▶ 在 YouTube 上观看 VR 模组预告片](https://youtu.be/k7Zs30qusLo)**

**我们优先考虑第一人称 VR 的沉浸感。** [1.0 版的目标](docs/ROADMAP.zh-CN.md)是让你只用左右两个 VR 控制器，配合手势、按键和摇杆，就能舒适地完成全部主线剧情。

**传统游戏手柄**的专门支持需要社区成员来实现。如果你愿意参与开发，欢迎先[提出操作方案](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md)，再[通过拉取请求提交代码供审核](CONTRIBUTING.md#gamepad-support)。

[头显内的帧率显示](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#帧率显示) · [查看完整选项](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#查看选项) · [更新 Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#卸载或更新)

## 选择从哪里开始

| 目的 | 从这里开始 |
| --- | --- |
| <img src="docs/images/play.svg" width="24" height="24" align="center" alt="">&nbsp;**体验 VR** | [Player 使用指南](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#安装与启动) · [下载版本](https://github.com/petonexus/ds2-vr-releases/releases) · [操作说明](docs/LIVE.md) |
| <img src="docs/images/roadmap.svg" width="24" height="24" align="center" alt="">&nbsp;**了解项目** | [1.0 路线图](docs/ROADMAP.zh-CN.md) · [已知问题](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#已知问题) |
| <img src="docs/images/test.svg" width="24" height="24" align="center" alt="">&nbsp;**分享测试** | [Playtest DS2 VR](docs/TESTING.md) · [`$ds2-vr-test`](.agents/skills/ds2-vr-test/SKILL.md) · [提交兼容性报告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · 测试通过也欢迎反馈。 |
| <img src="docs/images/feedback.svg" width="24" height="24" align="center" alt="">&nbsp;**反馈问题** | [搜索已有议题](https://github.com/petonexus/ds2-vr/issues) · [报告错误](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [提出建议](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="docs/images/build.svg" width="24" height="24" align="center" alt="">&nbsp;**参与开发** | [入门指南](docs/DEVELOPMENT.md) · [构建与测试](#构建与测试) · [技能指南](docs/DEVELOPMENT.md#optional-skills) |

> [!IMPORTANT]
> 开始游戏前请先[备份存档](docs/SAVES.md)。部分场景会裁掉选项文字。看不清内容时，请勿确认。

> [!WARNING]
> **Alpha 2 显存建议** · 推荐使用**显存至少为 16 GB** 的显卡。即使有 16 GB 显存，也可能出现画面异常、闪烁或卡顿。显存**达到 12 GB 但不足 16 GB** 时，请先用 [Ultra Performance](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#ultra-performance) 的 **Low** 档。显存**达到 10 GB 但不足 12 GB** 时，仅建议用同一设置进行实验性测试。显存不足 10 GB 的显卡尚未验证，不建议使用。
>
> 在一次短时间的 VR 测试中，我们使用 **RTX 4080 SUPER 16 GB**，将头显设为 **72 Hz**，八组画质选项全部设为 **Low**。整张显卡的显存占用**平均为 8.07 GiB，峰值为 8.31 GiB**。实际占用可能超过这次的峰值，这项测试也无法证明 8 GB 显存就够用。
>
> 请先将全部选项设为 **Low**，只有运行流畅时才逐步调高画质，[每次只调一组](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#微调画质)。
>
> 如果你用 10 GB 或 12 GB 显卡尝试过，无论运行是否正常，都欢迎[提交兼容性报告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md)。

<details>
<summary><strong>兼容性、测试设备和界面语言</strong></summary>

- 我们用早期版本（`aa9eb66`）在头显中体验了约一小时。完整主线仍待验证，最低显卡要求尚未确定。
- **早期 R47 版本的测试配置。** Steam 版 `1.10.89.0`、Windows 11、RTX 4080 SUPER 16 GB、Quest 3（90 Hz）、VDXR 和 Touch 控制器。Radeon 支持仍在实验阶段，暂不支持 Intel 显卡。
- 我们在同一张显卡上启用 Ultra Performance，[以 72 Hz 对 Alpha 2 做了两次短时间测试](https://github.com/petonexus/ds2-vr-releases/blob/main/README.zh-CN.md#测试环境)。
- **Player 和 VR 面板。** 界面支持英语和巴西葡萄牙语。安装前请查阅对应版本的发布说明。

</details>

## 构建与测试

在仓库根目录使用 CMake 3.20 或更高版本和 C++20 编译器运行八组独立测试。无需安装游戏或 OpenXR，也无需连接头显。

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

[项目文档](docs/README.zh-CN.md) · [Windows 完整构建](docs/BUILD.md) · [源码结构](docs/BUILD.md#source-map) · [贡献指南](CONTRIBUTING.md)

---

[**Petonexus**](https://github.com/petonexus) · [GPL-3.0-or-later](LICENSE) · [第三方声明](THIRD_PARTY.md) · [游戏许可协议](https://store.steampowered.com/eula/3280350_eula_0)
