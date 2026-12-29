# Death Stranding 2 VR

[English](README.md) · [Português do Brasil](README.pt-BR.md) · [Español](README.es.md) · **简体中文** · [日本語](README.ja.md)

[路线图](docs/ROADMAP.zh-CN.md) · [Player 版本](https://github.com/petonexus/ds2-vr-releases/releases) · [操作指南](docs/LIVE.md) · [参与贡献](CONTRIBUTING.md)

这是为 Windows 上的 Steam 版《Death Stranding 2: On the Beach》制作的免费非官方 VR 模组。你可以用第一人称视角行走，用 VR 控制器搬运货物、抬腕查看信息，还能用双手驾驶载具。

**R47 目前处于 Alpha 阶段，主要测试兼容性。** 本仓库包含 Windows 版模组、两个启动器、测试和构建工具。[Player 安装包](https://github.com/petonexus/ds2-vr-releases/releases)在另一个仓库发布。

> [!IMPORTANT]
> 模组会使用游戏原有的存档。**开始游戏前请先备份存档。** 部分场景会裁掉选项文字，只留下方向键图标，即使在 **Window** 模式下也可能发生。看不清选项时，请勿确认。

## 开始游戏

1. 阅读 [Player 使用指南](https://github.com/petonexus/ds2-vr-releases#install-and-play)和[版本说明](https://github.com/petonexus/ds2-vr-releases/releases)。如果已有安装包，请在 **Assets** 下下载包含 `DS2 VR Player.exe` 和 `README.txt` 的 Player ZIP 文件。GitHub 自动生成的 **Source code** 压缩包供开发者使用。
2. 关闭游戏，确认登录的是正确的 Steam 账号，等待云同步完成，然后[备份存档](docs/SAVES.md)。对照版本说明核对 ZIP 文件的 SHA-256 校验值。将文件解压到游戏目录以外的位置，按 `README.txt` 的说明安装或移除模组。
3. 连接 OpenXR 头显和 VR 控制器。使用 GeForce 显卡时，建议先选 **Balanced**。如需降低单眼输出分辨率上限，请选 **Light**。先关闭外部帧生成。在头显中选择 **Settings → Recenter** 重新校准视角。如果感到不适，请停止游戏。

Player、Dev 开发者启动器和 VR 面板目前支持英语和巴西葡萄牙语。首次启动时，如果 Windows 显示语言为葡萄牙语，界面会默认使用巴西葡萄牙语。其他情况下，包括语言检测失败时，默认使用英语。你可以在启动器顶部或头显中的 **Settings → Comfort → Language** 切换语言。之后会优先使用你保存的选择。

### 已测试的内容

我们用 R47 的一个早期版本（`aa9eb66`）在头显中玩了约一小时，完成了一次配送，体验了战斗，也试过查看地图和手动存档。完整主线仍待验证。你下载的具体版本做过哪些测试，请查看对应的版本说明。

| 项目 | 这次测试使用的配置 |
| --- | --- |
| 游戏 | Steam 版 `1.10.89.0`，Windows 11，Direct3D 12 |
| 电脑 | Core i5-13400F，64 GB 内存，RTX 4080 SUPER 16 GB |
| VR 设备 | Quest 3，90 Hz，Virtual Desktop OpenXR（VDXR），Touch 控制器 |
| 画面 | Native Framegen，大部分时间使用 Balanced，单眼最高 1792 × 2016 |

**最低显卡和显存要求尚未确定。** RTX 5070 等配置仍需测试。Radeon 显卡使用 AMD FSR，目前处于实验性支持阶段。暂不支持 Intel 显卡。

### 操作与已知问题

- 步行时，短按左手控制器的 **Menu** 键打开 VR 面板，长按打开游戏菜单。在游戏菜单中，长按 **Menu** 键一秒可打开 VR 面板。
- **菜单对摇杆没反应？** 先让左摇杆回中，把左手停在左耳旁，再拨动左摇杆，就能模拟方向键（D-pad）。无需按住 **Grip**。在菜单中，右手放在右耳旁也可以用右摇杆进行同样的操作。
- **只能看到方向键图标？** 请先面向正前方，看看选项文字是否仍被裁掉。不同版本的处理方式有所不同，请查看对应的版本说明。反馈时请注明版本、场景显示模式和视线方向，避免剧透。
- 从某些角度看，画面边缘可能被裁掉。有时一只眼睛看到的水面会比较暗。**Performance** 使用实验性的 **One Eye** 渲染模式，运动时可能出现画面异常。

在 Player 中打开 **How to play** 可以搜索手势。另请参阅[操作对照表](docs/LIVE.md)和[已知问题](https://github.com/petonexus/ds2-vr-releases#known-issues)。

## 参与项目

| 我想做什么 | 从这里开始 |
| --- | --- |
| 了解开发计划和 1.0 的发布标准 | [路线图](docs/ROADMAP.zh-CN.md) |
| 分享头显测试结果，即使一切正常也欢迎反馈 | [兼容性测试报告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) |
| 反馈问题或提出建议 | [已有议题](https://github.com/petonexus/ds2-vr/issues)和[贡献指南](CONTRIBUTING.md) |
| 在没有游戏或头显的情况下参与测试 | [独立构建与测试](README.md#build-and-test)，涵盖视角、手部追踪和移动等功能 |
| 构建模组或 Player | [Windows 开发指南](docs/BUILD.md) |
| 查找某项功能的代码 | [源码分层说明](src/README.md) |
| 首次贡献或使用编程助手 | [开发流程](docs/DEVELOPMENT.md)、[AGENTS.md](AGENTS.md) 和[四个可选技能](docs/DEVELOPMENT.md#optional-skills) |

代码、文档和问题报告请使用英语。反馈时，请注明游戏和模组版本、显卡型号、尝试的操作和实际结果。如果是画面问题，请补充头显型号、OpenXR 运行时、实际刷新率、帧生成模式、渲染比例以及哪只眼睛受到影响。请避免剧透，勿公开个人信息、存档、录屏或诊断 ZIP 文件。

## 作者与许可

本项目由 Marco（[petonexus](https://github.com/petonexus)）维护。手部动作平滑处理、分段转向和相关测试沿用了 Marco 早前在 Trails VR 项目中的工作。

项目默认采用 [GPL-3.0-or-later](LICENSE) 许可证。部分文件另有许可声明，例如 `GPL-3.0-only`。详见文件头和[第三方声明](THIRD_PARTY.md)。

使用模组或参与开发前，请阅读[游戏许可协议](https://store.steampowered.com/eula/3280350_eula_0)。本项目由玩家独立制作，与 Kojima Productions、Sony Interactive Entertainment 或 Nixxes 没有关联。所有商标均归各自所有者所有。
