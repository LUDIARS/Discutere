# 設計と構成

[概要](../README.ja.md) · [English](design.md)

[補助 CLI](commands.ja.md) 単独で資料のインポートや一覧表示ができる。`native/` の C++20 サーバーは議論の画面と[稼働確認・管理画面](api.ja.md)を HTTP で提供する。

ゲームメカニクス、観察、仮説、結論を関連付けて記録する。知識は一つのワークスペースに集約されるため、インポート前に共有範囲を確認する。

| ディレクトリ | 役割 |
| --- | --- |
| `native/src/flow/` | 議論の進行と Web 画面 |
| `native/src/core/` | ゲームの知識と議論の操作 |
| `native/src/api/` | HTTP リクエストの処理 |
| `native/sidecar/` | 補助の実行ファイル (文書抽出、常駐ワーカーの登録・送信) |
| `scripts/` | CLI ツール (Node.js) |

ビルドは[セットアップ](setup.ja.md)、データの復旧は[バックアップの復元](spec-fragments.ja.md#バックアップの復元)を参照する。
