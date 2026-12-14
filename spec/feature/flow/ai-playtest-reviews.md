# AI 試遊感想（SPEC-DI-AI-PLAYTEST-REVIEWS）

Actio `41a3f2dc-6a26-40a3-914a-1f17526e307c`、`3259cd8c-747c-453a-b63b-435c12c5a363`。

試遊連携の C++ 実装と回帰テストは `praesidium.json` に登録する。CMake ビルドとセットアップ前の Praesidium は、同じ追跡済み Augur 契約ランタイムヘッダーを参照する。
試遊契約ランタイムは Discutere の共通環境変数リーダーを使い、`VESTIGIUM_LOGS_DIR` に指定した UTF-8 パスへ観測ログを書き込む（PR #4003、Actio `37ee6778-714c-4851-85dd-64da25da66a5`）。

`POST /api/persona-bridge/ai-playtest-reviews` は既存 `persona-bridge:write` サービス Bearer または固定トークンで認証する。`Idempotency-Key` は `run_id` と完全一致する。

運用モードで認証を切り替える（決定: neco 2026-12-13「API の経路は残す。ソロモード（個人プロダクト：個人ログインで API を使わずトークン待ちなし）と組織モード（API キー・トークン前提）を作り設定で切り替える。今回はソロで動かす」）。モードは `mode`（`solo` | `org`、既定 `org`）で、env `DISCUTERE_MODE` > `discutere.config.json` の `mode` > 既定の順に決まる。大小文字と前後の空白は無視し、それ以外の値は警告を出して `org` で動かす（起動は止めない）。

- 組織モード（`org`）: Bearer（`persona-bridge:write` サービストークンまたは固定トークン）が必須。`DISCUTERE_PERSONA_BRIDGE_TOKEN` が未設定・32 文字未満なら 503、違えば 401。loopback からの要求も同じ。
- ソロモード（`solo`）: `DISCUTERE_PERSONA_BRIDGE_TOKEN` が未設定（空）なら、loopback のトークン無し要求だけ受ける。条件は、Authorization ヘッダが無いこと、接続元が loopback（`127.0.0.1` / `::1` / `::ffff:127.0.0.1`）であること、Host が `localhost` / `127.0.0.1` / `[::1]` であること（同じ PC から中継するトンネル越しの要求を拒むため）、Origin が無いか要求と同じ origin であること（別サイトのブラウザから送らせる要求を拒むため）。それ以外は組織モードと同じ判定になる。トークンを設定した場合は、loopback からの要求でもトークン（またはサービストークン）が要る。Authorization を付けた要求は検証し、違えば 401。loopback 以外からのトークン無し要求は 503 / 401。32 文字未満のトークンを設定した場合はこの例外に当たらず 503。

`/api/persona-bridge/impressions`（人の感想）はどちらのモードでもこの例外を持たない（匿名の声が KG・声の RAG・ペルソナ統計に入るため、送り手を常にトークンで確かめる）。

必須項目は `origin: "ai"`、`source: "ai-autoplayer"`、`run_id`、`game_id`、`game_title`、`summary`、`good`、`bad`、`confusions`、`reflection`、`played_at`。`good` と `bad` は各 1〜8 件、`confusions` は 0〜8 件。各項目は `aspect`（`ux` / `control` / `game`）、`text`、`evidence`（`ticks` / `shots` の非負安全整数配列、各最大 100 件）。`reflection` は 1〜8 行。`played_at` は Voluptas が正規化した UTC ISO 日時。未知の項目や形式違反は 400。

`ai_playtest_review` に初回の内容を保存し、初回は 201、再送は 200 で `{"ok":true,"run_id":"…"}` を返す。AI 感想は人の感想、声の RAG インデックス、ペルソナ統計に取り込まない。ゲームタイトルまたは ID に一致するレビューを議論ペーパーとプロンプトの専用欄に表示する。機密・内部タグでは外部の感想を参照しない。
