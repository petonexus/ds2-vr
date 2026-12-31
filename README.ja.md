# ![Death Stranding 2 VR](docs/images/header.svg)

[English](README.md) · [Português](README.pt-BR.md) · [Español](README.es.md) · [简体中文](README.zh-CN.md) · **日本語**

**Alpha 4**　Steam 版『DEATH STRANDING 2: ON THE BEACH』用の無料の非公式 VR MOD です。一人称視点で歩き、両手で荷物を運び、モーションコントローラーで乗り物を運転できます。

Alpha 4 では、任意で使えるマガジンの物理的な挿入操作を追加し、ステレオ表示への復帰を改善しました。補助付きのリロードも引き続き利用できます。このビルドは実機のヘッドセットでのテストがまだ必要です。

Player の [Controls](docs/LIVE.md#customize-the-controllers) で 13 種類の操作の割り当てを変更できます。既定のプロファイルは Meta Quest です。Valve Index は試験対応です。変更の取り消し、PC からのプロファイルごとの初期化、JSON ファイルでの設定の共有が可能です。新しい割り当ては実機での検証が必要です。

Player の **Home → Headset and controllers → Menu button** で、Menu ボタンと左スティックの押し込み（L3）または右スティックの押し込み（R3）の機能を入れ替えられます。保存してゲームを再起動してください。初期設定は左コントローラーの Menu ボタンです。

ヘッドセットで **Settings → Experimental → Ladder placement** を開くと、**Stabilized** または **Head aiming** を試せます。初期設定は **Immersive** です。この設定ははしごの設置方法にだけ適用されます。

FPS カウンターを小さくし、視野の中心に近づけました。テクスチャを再利用し、会話の選択肢を自動で表示し直す前に、新しく取得した文字情報を確認します。BT の群れの近くや高架道路で発生するカクつきは引き続き調査中です。

Alpha 2.4 より後のバージョンでは、**VR Controller Compatibility** は初期設定でオンです。コントローラーが振動しても **B** でガイドを閉じたあとにメニューが反応しない場合は、Player の **Home → Headset and controllers** でこの設定がオンになっているか確認してください。変更した場合は、設定を保存してゲームを再起動してください。

左手首を見ると装備ホイールのチュートリアルが始まります。**Menu → Guide** からスキップしたり、もう一度試したりできます。

**[▶ YouTube で VR MOD のトレーラーを見る](https://youtu.be/k7Zs30qusLo)**

**一人称視点の VR ならではの没入感を重視しています。** [バージョン 1.0 の目標](docs/ROADMAP.ja.md)は、左右の VR コントローラーだけで、ジェスチャーやボタン、スティックを使ってキャンペーンを最後まで快適に遊べるようにすることです。

**ゲームパッド**向けの操作を追加するには、コミュニティの方による実装が必要です。実装に興味がある方は、[操作方法を提案](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md)し、[プルリクエストでコードをレビューに出してください](CONTRIBUTING.md#gamepad-support)。

[VR での FPS 表示](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#vr-での-fps-表示) · [選択肢を読む](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#選択肢を読む) · [Player の更新](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#削除と更新)

## 目的に合わせて選ぶ

| 目的 | 関連リンク |
| --- | --- |
| <img src="docs/images/play.svg" width="24" height="24" align="center" alt="">&nbsp;**VR で遊ぶ** | [Player ガイド](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#インストールと起動) · [リリース一覧](https://github.com/petonexus/ds2-vr-releases/releases) · [操作方法](docs/LIVE.md) |
| <img src="docs/images/roadmap.svg" width="24" height="24" align="center" alt="">&nbsp;**開発状況** | [1.0 までのロードマップ](docs/ROADMAP.ja.md) · [既知の問題](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#既知の問題) |
| <img src="docs/images/test.svg" width="24" height="24" align="center" alt="">&nbsp;**動作報告** | [Playtest DS2 VR](docs/TESTING.md) · [`$ds2-vr-test`](.agents/skills/ds2-vr-test/SKILL.md) · [動作環境を報告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · 問題なく遊べた場合の報告も役立ちます。 |
| <img src="docs/images/feedback.svg" width="24" height="24" align="center" alt="">&nbsp;**意見を送る** | [既存の報告を検索](https://github.com/petonexus/ds2-vr/issues) · [不具合の報告](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [機能の提案](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="docs/images/build.svg" width="24" height="24" align="center" alt="">&nbsp;**開発に参加** | [はじめに](docs/DEVELOPMENT.md) · [ビルドとテスト](#ビルドとテスト) · [スキル一覧](docs/DEVELOPMENT.md#optional-skills) |

> [!IMPORTANT]
> プレイ前に[セーブデータをバックアップ](docs/SAVES.md)してください。一部のシーンでは選択肢の文字が見切れます。内容が読めないまま選択を確定しないでください。

> [!WARNING]
> **Alpha 2 の VRAM** · **16 GB 以上**を推奨します。16 GB でも映像の乱れやちらつき、カクつきが起きることがあります。**12 GB 以上 16 GB 未満**では [Ultra Performance](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#ultra-performance) の **Low** から始めてください。**10 GB 以上 12 GB 未満**では同じ設定での試験的な利用に限ります。10 GB 未満は動作未確認のため、おすすめしません。
>
> **RTX 4080 SUPER 16 GB** を使い、**72 Hz** で全 8 グループを **Low** にして短時間の VR テストを行いました。GPU 全体の VRAM 使用量は**平均 8.07 GiB、ピーク 8.31 GiB** でした。使用量がこのピークを超えることもあり、8 GB の GPU で足りるかどうかは判断できません。
>
> まずはすべて **Low** にし、動作が滑らかな場合だけ [1 グループずつ画質を上げてください](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#画質を調整する)。
>
> 10 GB または 12 GB の GPU で試した方は、問題の有無を問わず[結果をお知らせください](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md)。

<details>
<summary><strong>互換性、検証環境、対応言語</strong></summary>

- 以前のビルド（`aa9eb66`）で約 1 時間、ヘッドセットでプレイしました。キャンペーン全編は未検証で、必要な GPU の最低性能も未確定です。
- **以前の R47 ビルドの検証環境。** Steam 版 `1.10.89.0`、Windows 11、RTX 4080 SUPER 16 GB、Quest 3（90 Hz）、VDXR、Touch コントローラー。Radeon への対応は試験段階で、Intel 製 GPU は未対応です。
- 同じ GPU で Ultra Performance を使い、[Alpha 2 を 72 Hz で短時間ずつ 2 回テスト](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md#動作確認に使用した環境)しました。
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
