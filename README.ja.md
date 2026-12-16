# Discutere

[English](README.md) · [![CI](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml)

Discutere はゲーム設計の議論を支援するツール。設計意図とプレイヤーのフィードバックを比較し、想定と実際のプレイ体験が異なる原因を検証する。

## 機能一覧

| 機能 | 内容 |
| --- | --- |
| 設計チェック | ゲームルールの矛盾や、ステージの配置と要求スキルの整合性をチェックする。 |
| Discord で議論する | スラッシュコマンドで議題を指定し、チャンネル内で議論を開始する。 |
| 議論の管理 | キューから進行中の議論、未解決の課題、検証待ちの仮説を確認する。 |
| 仮説の検証 | 仮説を論理面やプレイヤーの反応から検証し、採用または棄却する。 |
| 結論のレビュー | 結論を一覧表示し、課題ごとに議論のログと判断の根拠を確認する。 |
| データの入出力 | Markdown をインポートし、ゲームメカニクスを一覧表示する。仮説や課題の根拠を Markdown 形式でエクスポートする。 |
| 運用管理 | 議論キューとエンジンの状態を確認する。ルールの自動実行を停止・再開し、設定済みの S3 バケットにデータをバックアップする。 |

議論と管理機能の利用範囲は、連携先とユーザー権限によって決まる。

[機能ガイド](docs/features.ja.md) · [コマンド一覧](docs/commands.ja.md) · [HTTP API](docs/api.ja.md)

## セットアップ

- **配布版を使う**　[GitHub Releases](https://github.com/LUDIARS/Discutere/releases) で対象環境のバイナリを確認する。実行ファイルがない場合は CMake でビルドする。
- **ソースからビルドする**　[ビルド手順](docs/setup.ja.md#cmake-でビルド)に従って C++20 サーバーをビルドし、ローカルで起動する。

ローカル開発では Discord なしで起動できる。本番起動時の条件は [Discord 連携](docs/discord.ja.md)を参照。

[設計と構成](docs/design.ja.md) · [検証と復旧](docs/spec-fragments.ja.md) · [バックアップの復元](docs/spec-fragments.ja.md#バックアップの復元)

## 依存・連携リポジトリ

| リポジトリ | 区分 | 用途 |
| --- | --- | --- |
| [Lapilli](https://github.com/LUDIARS/Lapilli) | サブモジュール | LLM 呼び出しと感情分析の共通ライブラリ |
| [Canalis](https://github.com/LUDIARS/Canalis) | サブモジュール | Notion ページなどの外部データ取得 |
| [Fundamentum](https://github.com/LUDIARS/Fundamentum) | サブモジュール | 議論データのエクスポート |
| [Vestigium](https://github.com/LUDIARS/Vestigium) | サブモジュール | ログ管理用のサブモジュール。CI で取得 |
| [Lorica](https://github.com/LUDIARS/Lorica) | サブモジュール | C++ ビルドのセキュリティチェック |
| [AIFormat](https://github.com/LUDIARS/AIFormat) | CI | CI の共通チェック |
| [Excubitor](https://github.com/LUDIARS/Excubitor) | 連携 | サービスの起動と環境変数の管理 |
| [Cernere](https://github.com/LUDIARS/Cernere) | 連携 | サービス間認証 |
| [Histrio](https://github.com/LUDIARS/Histrio) | 連携 | ペルソナのテンプレート登録と参照 |
| [Volputas](https://github.com/LUDIARS/Volputas) | 連携 | プレイヤーのフィードバック取得（サービス名は Voluptas） |
| Ingenium | 連携 | AI プレイテストの結果を受信 |
| [Concordia](https://github.com/LUDIARS/Concordia) | 連携 | 議論の結論を改善案として送信 |

## ライセンス

MIT
