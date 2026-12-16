# HTTP API

[概要](../README.ja.md) · [English](api.md)

[常駐サーバー](setup.ja.md)の読み取り専用エンドポイントを抜粋しています。接続先は環境で設定したサービスの URL です。管理用の経路は信頼できるネットワーク内に限定し、その環境で認められた管理者権限で利用してください。

| リクエスト | 成功時の応答 |
| --- | --- |
| `GET /health` | JSON で `{"status":"ok","service":"discutere"}` を返します。確認できるのは HTTP プロセスの稼働です。 |
| `GET /api/admin/status` | JSON の `persona_engine_attached`、`rules_runtime_enabled`、`persona_count`、`rule_count` で接続状態、ルールの稼働状態、各件数を確認できます。 |
| `GET /api/admin/queue` | ワークスペースの進行中の議論、未解決の課題、検証待ちの仮説と集計を JSON の `activeSessions`、`openGaps`、`pendingHypotheses`、`totals` で返します。 |
| `GET /api/admin/dashboard` | 管理画面を HTML で返します。 |

管理用の3経路には管理者権限が必要です。ユーザー ID が空の場合は 401、権限不足の場合は 403 を返します。HTTP が正常でもエンジンが接続されているとは限りません。件数を読む前に `persona_engine_attached` を確認してください。
