# 設計と構成

[概要](../README.ja.md) · [English](design.md)

Node.js の CLI 単独で資料の取り込みや一覧表示ができます。Discord 連携を設定した場合、`native/` の C++20 サーバーは Discord Gateway との常時接続でイベントを受信します。Discord コマンド用の公開エンドポイントは不要です。HTTP サーバーは[稼働確認と管理画面](api.ja.md)も提供します。

ゲームの仕組み、観察、仮説、結論を関連付けて記録します。複数の Discord サーバーの知識を一つのワークスペースに集約できるため、取り込み前に共有範囲を確認してください。

| ディレクトリ | 役割 |
| --- | --- |
| `native/src/discord_hook/` | Discord コマンドの定義、権限確認、処理の振り分け |
| `native/src/core/` | ゲームの知識と議論の操作 |
| `native/src/api/` | HTTP リクエストの処理 |
| `scripts/` と `native/sidecar/` | Node.js ツール、文書抽出、アーカイブ作成の補助 |

ビルドは[セットアップ](setup.ja.md)、データの復旧は[バックアップの復元](spec-fragments.ja.md#バックアップの復元)を参照してください。
