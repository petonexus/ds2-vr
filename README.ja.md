# ![Death Stranding 2 VR](docs/images/header.svg)

[English](README.md) · [Português](README.pt-BR.md) · [Español](README.es.md) · [简体中文](README.zh-CN.md) · **日本語**

**R47 · Alpha 2**　Steam 版『DEATH STRANDING 2: ON THE BEACH』用の無料の非公式 VR MOD です。一人称視点で歩き、両手で荷物を運び、モーションコントローラーで乗り物を運転できます。

[VR での FPS 表示](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#vr-での-fps-表示) · [選択肢を読む](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#選択肢を読む) · [Player の更新](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#削除と更新)

## 目的に合わせて選ぶ

| 目的 | 関連リンク |
| --- | --- |
| <img src="docs/images/play.svg" width="24" height="24" align="center" alt="">&nbsp;**VR で遊ぶ** | [Player ガイド](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#インストールと起動) · [リリース一覧](https://github.com/petonexus/ds2-vr-releases/releases) · [操作方法](docs/LIVE.md) |
| <img src="docs/images/roadmap.svg" width="24" height="24" align="center" alt="">&nbsp;**開発状況** | [1.0 までのロードマップ](docs/ROADMAP.ja.md) · [既知の問題](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#既知の問題) |
| <img src="docs/images/test.svg" width="24" height="24" align="center" alt="">&nbsp;**動作報告** | [動作環境を報告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · 問題なく遊べた場合の報告も役立ちます。 |
| <img src="docs/images/feedback.svg" width="24" height="24" align="center" alt="">&nbsp;**意見を送る** | [既存の報告を検索](https://github.com/petonexus/ds2-vr/issues) · [不具合の報告](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [機能の提案](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="docs/images/build.svg" width="24" height="24" align="center" alt="">&nbsp;**開発に参加** | [はじめに](docs/DEVELOPMENT.md) · [ビルドとテスト](#ビルドとテスト) · [スキル一覧](docs/DEVELOPMENT.md#optional-skills) |

> [!IMPORTANT]
> プレイ前に[セーブデータをバックアップ](docs/SAVES.md)してください。一部のシーンでは選択肢の文字が見切れます。内容が読めないまま選択を確定しないでください。

<details>
<summary><strong>互換性、検証環境、対応言語</strong></summary>

- 以前のビルド（`aa9eb66`）で約 1 時間、ヘッドセットでプレイしました。キャンペーン全編は未検証で、必要な GPU の最低性能も未確定です。
- **検証環境。** Steam 版 `1.10.89.0`、Windows 11、RTX 4080 SUPER 16 GB、Quest 3（90 Hz）、VDXR、Touch コントローラー。Radeon への対応は試験段階で、Intel 製 GPU は未対応です。
- **Player と VR パネル。** 英語とブラジルポルトガル語に対応しています。インストール前に対象バージョンのリリースノートをご確認ください。

</details>

## ビルドとテスト

リポジトリのルートで CMake 3.20 以降と C++20 コンパイラを使って8 組の単体テストを実行できます。ゲーム、ヘッドセット、OpenXR は不要です。

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

[ドキュメント](docs/README.ja.md) · [Windows 向けビルド](docs/BUILD.md) · [コードの構成](docs/BUILD.md#source-map) · [貢献ガイド](CONTRIBUTING.md)

---

[**Petonexus**](https://github.com/petonexus) · [GPL-3.0-or-later](LICENSE) · [第三者の著作物に関する表記](THIRD_PARTY.md) · [ゲームの使用許諾契約](https://store.steampowered.com/eula/3280350_eula_0)
