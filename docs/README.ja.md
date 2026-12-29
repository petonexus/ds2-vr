# Death Stranding 2 VR · ドキュメント

[English](README.md) · [Português](README.pt-BR.md) · [Español](README.es.md) · [简体中文](README.zh-CN.md) · **日本語**

[プロジェクト概要](../README.ja.md) · [ロードマップ](ROADMAP.ja.md) · [Player ガイド](https://github.com/petonexus/ds2-vr-releases/blob/main/README.ja.md)

**バージョンを確認してください。** Player ガイドが新しいアルファ版について説明している場合があります。対象の ZIP に同梱された説明書と、リリースノートに記載されたソースのコミットをご参照ください。

## 初めての貢献

CMake と C++20 コンパイラで[スナップターンの練習](DEVELOPMENT.md#first-ten-minutes)ができます。ゲームやヘッドセットは不要です。ビルドせずにテスト結果の報告や説明文の改善でも参加できます。リンク先の技術資料は主に英語です。

| 目的 | 参考資料 |
| --- | --- |
| <img src="images/test.svg" width="22" height="22" alt="" align="center"> **結果や意見を送る** | [動作報告](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · [不具合](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [機能提案](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **コードを探す** | [コードの構成](BUILD.md#source-map) · [アーキテクチャ](ARCHITECTURE.md) |
| <img src="images/play.svg" width="22" height="22" alt="" align="center"> **ジェスチャーの変更** | [入力処理をたどる](ARCHITECTURE.md#follow-a-gesture) · [操作方法の確認](LIVE.md#control-table) |
| <img src="images/feedback.svg" width="22" height="22" alt="" align="center"> **説明文の修正** | [画面のファイル](ARCHITECTURE.md#interface-text-and-settings) · [Player のチェックリスト](../.agents/skills/ds2-vr-player/SKILL.md) · [文書の確認](DEVELOPMENT.md#documentation-changes) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Windows でビルド** | [環境構築](BUILD.md#full-development-build) · [テストの選択](BUILD.md#choosing-a-check) · [パッケージ作成](BUILD.md#package-the-player) |
| <img src="images/roadmap.svg" width="22" height="22" alt="" align="center"> **プルリクエストの準備** | [貢献ガイド](../CONTRIBUTING.md) · [機能のデモ](../CONTRIBUTING.md#show-the-feature-in-action) · [任意のスキル](DEVELOPMENT.md#optional-skills) · [PR テンプレート](../.github/pull_request_template.md) |

## ビルドや配布物に影響するファイル

- [操作一覧](LIVE.md#editing-the-guide)は VR パネルと Player の両方で使います。各行の名前を維持し、ポルトガル語訳とイラストも確認してください。
- ZIP には[英語版](player/README.txt)と[ポルトガル語版](player/LEIA-ME.txt)のガイドが入ります。[パッケージ作成ツール](../tools/player_package.py)がバージョンとハッシュ値を挿入します。[両方のガイドのテスト](../tools/tests/test_player_package.py)をご確認ください。
- [フック一覧](hooks/1.10.89.0.md)は [game.toml](../game.toml) に記載のゲームバージョンに対応しています。検証ツールが表を読み取り、コードとの整合性を確認します。

プレイ前に[セーブデータをバックアップ](SAVES.md)してください。公開の不具合報告には個人情報、ログ、録画、セーブデータを含めず、機密性の高い問題は[セキュリティガイド](../SECURITY.md)に従って報告してください。
