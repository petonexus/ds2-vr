# Death Stranding 2 VR

[English](README.md) · [Português do Brasil](README.pt-BR.md) · [Español](README.es.md) · [简体中文](README.zh-CN.md) · **日本語**

[ロードマップ](docs/ROADMAP.ja.md) · [Player のリリース](https://github.com/petonexus/ds2-vr-releases/releases) · [操作方法](docs/LIVE.md) · [開発への参加](CONTRIBUTING.md)

Windows 用 Steam 版『DEATH STRANDING 2: ON THE BEACH』を VR で遊べる、無料の非公式 MOD です。一人称視点で歩きながら、モーションコントローラーで荷物をつかんだり、手首の表示を確認したり、乗り物を運転したりできます。

**R47** は互換性の検証を目的としたアルファ版です。このリポジトリには Windows 用 MOD、2 種類のランチャー、テスト、ビルドツールが含まれています。[Player の配布パッケージ](https://github.com/petonexus/ds2-vr-releases/releases)は別のリポジトリにあります。

> [!IMPORTANT]
> この MOD は普段のセーブデータを使用します。プレイ前に必ずバックアップを取ってください。一部のシーンでは、Window モードでも選択肢の文字が画面からはみ出し、方向パッドのアイコンしか見えないことがあります。内容を読めないまま選択を確定しないでください。

## プレイを始めるには

1. [Player ガイド](https://github.com/petonexus/ds2-vr-releases#install-and-play)と[リリースノート](https://github.com/petonexus/ds2-vr-releases/releases)を確認します。パッケージが公開されている場合は、**Assets** から `DS2 VR Player.exe` と `README.txt` が入った MOD の ZIP をダウンロードしてください。GitHub が自動生成する「Source code」は開発用です。
2. ゲームを終了し、Steam アカウントを確認します。同期が終わったら[セーブデータをバックアップ](docs/SAVES.md)してください。ZIP の SHA-256 がリリースノートの値と一致することを確認し、ゲームフォルダーの外に展開します。MOD のインストールと削除は `README.txt` の手順に従ってください。
3. OpenXR 対応ヘッドセットとコントローラーを接続します。GeForce ではまず **Balanced** をお試しください。解像度の上限を下げるには **Light** を選びます。最初は外部ツールによるフレーム生成をオフにして、VR 内の **Settings → Recenter** で正面の位置を合わせてください。気分が悪くなったらプレイを中止してください。

Player、開発用ランチャー、VR パネルの表示言語は英語とブラジルポルトガル語の 2 言語です。初回は Windows の言語がポルトガル語ならブラジルポルトガル語、それ以外の場合や言語を検出できない場合は英語になります。保存済みの設定があればそちらが優先されます。ランチャー上部の言語メニューまたは VR 内の **Settings → Comfort → Language** で変更できます。

### 動作確認の範囲

R47 の以前のビルド（`aa9eb66`）では、ヘッドセットを使ってゲーム冒頭の約 1 時間をプレイし、配送、戦闘、マップ操作、手動セーブを確認しました。ダウンロードしたビルドでの検証内容は、そのバージョンのリリースノートをご覧ください。キャンペーン全編を通しての検証はまだ済んでいません。

| 項目 | 検証に使用した構成 |
| --- | --- |
| ゲーム | Steam 版 `1.10.89.0`、Windows 11、Direct3D 12 |
| PC | Core i5-13400F、メモリ 64 GB、RTX 4080 SUPER 16 GB |
| VR | Quest 3（90 Hz）、Virtual Desktop OpenXR（VDXR）、Touch コントローラー |
| 映像 | Native Framegen、主に Balanced、片目あたり最大 1792 × 2016 |

**必要な GPU の最低性能と VRAM の最低容量はまだ確定していません。** RTX 5070 を含む他の構成でも検証が必要です。Radeon では AMD FSR を使った試験的な対応を行っています。Intel 製 GPU は未対応です。

### 操作方法と既知の問題

- 徒歩での移動中に左コントローラーの Menu ボタンを短く押すと VR パネルが、長押しするとゲームのメニューが開きます。ゲームのメニューを開いているときは、Menu を 1 秒間長押しすると VR パネルが開きます。
- **メニューでスティックが反応しないとき**は、左スティックをいったん中央に戻し、左手を左耳の横に持っていきます。そのまま左スティックを倒すと方向パッド（D-pad）として使えます。Grip を押す必要はありません。メニューでは右手と右スティックでも同じ操作ができます。
- **方向パッドのアイコンしか見えないとき**は、正面を向いたり、手を耳の横に持っていったりすると選択肢の見え方が変わるか、ネタバレを避けてお知らせください。
- 視線の角度によって映像の端が切れたり、片目だけ水が暗く見えたりすることがあります。**Performance** では試験的な One Eye 描画を使っているため、動くと映像が乱れることがあります。

Player の **How to play** でジェスチャーを検索できます。[既知の問題の一覧](https://github.com/petonexus/ds2-vr-releases#known-issues)もご覧ください。

## 開発や検証に参加するには

| 目的 | 参考資料 |
| --- | --- |
| 1.0 に向けた開発計画を知る | [ロードマップ](docs/ROADMAP.ja.md)でキャンペーンの検証、動作の改善、新しいジェスチャーの計画を確認できます。 |
| ヘッドセットでの検証結果を共有する | [動作環境と結果を報告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md)。問題なく遊べた場合の報告も役立ちます。 |
| 不具合を報告する、改善を提案する | [Issues](https://github.com/petonexus/ds2-vr/issues)、[貢献ガイド](CONTRIBUTING.md) |
| 操作方法を確認する | [VR パネルで使われている操作一覧](docs/LIVE.md) |
| ゲームやヘッドセットなしでテストする | [視点や手の動き、移動に関する単体テスト](README.md#build-and-test) |
| MOD や Player をビルドする | [Windows 開発ガイド](docs/BUILD.md) |
| 変更したい機能のコードを探す | [ソースコードの構成](src/README.md) |
| 初めて開発に参加する、コーディングエージェントを使う | [開発の流れ](docs/DEVELOPMENT.md)、[AGENTS.md](AGENTS.md)、[任意で使えるスキル](docs/DEVELOPMENT.md#optional-skills) |

不具合の報告には、ゲームと MOD のバージョン、GPU、試した操作、実際に起きたことを記載してください。映像の問題の場合は、ヘッドセット、OpenXR ランタイム、実際のリフレッシュレート（Hz）、フレーム生成モード、描画スケール、左右どちらの目で起きたかもお知らせください。ネタバレや個人情報の記載は避け、セーブデータ、録画、診断用 ZIP は公開しないでください。コード、ドキュメント、報告の提出には英語をお使いください。

## 作者とライセンス

Marco（[petonexus](https://github.com/petonexus)）がプロジェクトを管理しています。手の動きの平滑化、スナップターン、関連するテストには、Marco が以前 Trails VR で開発したものを活用しています。

プロジェクトの標準ライセンスは [GPL-3.0-or-later](LICENSE) です。一部のファイルには `GPL-3.0-only` など個別のライセンス表記があります。各ファイルの冒頭と[第三者の著作物に関する表記](THIRD_PARTY.md)をご確認ください。

MOD の使用や開発への参加に先立ち、[ゲームの使用許諾契約](https://store.steampowered.com/eula/3280350_eula_0)をお読みください。本プロジェクトはファンが独自に運営しており、コジマプロダクション、ソニー・インタラクティブエンタテインメント、Nixxes とは関係ありません。各商標はそれぞれの権利者に帰属します。
