# Discutere

[![CI](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml)

狙ったゲーム体験とプレイヤーが感じた体験をDiscord上で突き合わせる議論ボットです。

[English](README.md) · [機能一覧](docs/features.md) · [設計・ディレクトリ構成](docs/design.md) · [セットアップ](docs/setup.md) · [暫定仕様](docs/spec-fragments.md)

## 役割

設計者の意図とプレイヤーの反応を分けて記録し、両者のずれを説明する仮説を立てます。議論では、その仮説をゲームの変更でどう検証するかを考えます。

## ビルドと動作確認

[セットアップ](docs/setup.md)に沿って C++20 の常駐サービスをビルドし、テストします。ボットは Discord Gateway に接続します。Node.js は補助ツールやサイドカーで使います。

[Discord の設定](spec/setup/discord.md) · [LLM の設定](spec/setup/llm.md) · [CLI 一覧](docs/setup.md#cli-commands) · [複数サーバの設定](spec/setup/multi-server.md) · [バックアップ設定](spec/setup/backup.md)

設定は環境変数、`discutere.config.json`、既定値の順で優先されます。運用時は Excubitor が Vault から秘密情報を注入します。起動方法は上のセットアップを参照してください。

## Discord コマンド

主なコマンドと[実装上の権限](native/src/discord_hook/command_router.cpp)を示します。

| コマンド | 操作 | 利用者 |
| --- | --- | --- |
| `/propose statement:<仮説>` | 検証する仮説を提案 | 全員 |
| `/validate mode:theory\|emotion` | hypothesis を検証 | 全員 |
| `/integrate` | 検証済 hypothesis を統合 (採用) | 全員 |
| `/reject` | hypothesis を棄却 | 全員 |
| `/discutere-status` | 議論エンジンの稼働状態を確認 | 管理者 |
| `/discutere-queue` | 議論キュー (進行中 session / 未処理 gap / 検証待ち仮説) を可視化 | 全員 |
| `/discutere-kill enabled:true\|false` | 自走を再開（true）または停止（false） | 管理者 |
| `/discutere-backup` | 学習データを今すぐ S3 にバックアップ | 管理者 |

[設定項目一覧](spec/setup/config-reference.md) · [バックアップの復元](spec/feature/backup/DESIGN.md#復元-リストア) · [MIT ライセンス](LICENSE)
