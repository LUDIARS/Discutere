# HTTP API

[概要](../README.ja.md) · [English](api.md)

[常駐サーバー](setup.ja.md)の読み取り専用エンドポイントを以下に示す。接続先には各環境のサービス URL を使う。管理用エンドポイントは信頼できるネットワーク内に限定し、その環境で認められた管理者権限で利用する。

| リクエスト | 成功時の応答 |
| --- | --- |
| `GET /health` | JSON で `{"status":"ok","service":"discutere"}` を返す。HTTP プロセスの稼働のみをチェックする。 |
| `GET /api/admin/status` | JSON の `persona_engine_attached`、`rules_runtime_enabled`、`persona_count`、`rule_count` で接続状態、ルールの稼働状態、各件数を確認できる。 |
| `GET /api/admin/queue` | ワークスペースの進行中の議論、未解決の課題、検証待ちの仮説と集計を JSON の `activeSessions`、`openGaps`、`pendingHypotheses`、`totals` で返す。 |
| `GET /api/admin/dashboard` | 管理画面を HTML で返す。 |

管理用の3つのエンドポイントは管理者権限を要求する。ユーザー ID が空の場合は 401、権限不足の場合は 403 を返す。HTTP が正常でもエンジンが接続されているとは限らない。件数を確認する前に `persona_engine_attached` を確認する。
