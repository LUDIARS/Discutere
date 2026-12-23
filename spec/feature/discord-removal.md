# Discord 接続の撤去

status: 実装 (2026-12-24, neco 指示「Discord依存を除外しよう」)

## 目的

Discord とのやり取り (通知・結論の投稿・ペルソナ名義の投稿・投稿者の本人確認) は Concordia の役割とする。
Discutere は Discord に接続せず、Bot トークン・サーバー ID・管理者 ID を読まない。議論の入口は Web (`/flow`・`/chat`・
`/survey`・`/level-check`) と Slack。

## Web に移した機能

| 機能 | 入口 |
|---|---|
| 止まった議論のやり直し・再議論 | `POST /api/flow/:session/redo` / `/rediscuss` |
| ユーザーの声の収集と類似ゲームの混合 | `/flow` の開始フォーム |
| ペーパーへの材料追加 | `POST /api/flow/:session/paper/enrich` |
| まとめと HTML の書き出し | `GET /api/flow/:session/transcript` |
| レベルの整合性診断 | `GET /level-check` / `POST /api/level-check` |

## 撤去した機能

- 進行役への調整指示 (bot へのメンション) と、絵文字リアクションによる採点。
- `/debate` (議論パーティ)、`/mechanics-check` の単発診断、ペーパー不足事項のフォーム、`/discutere-backup`。
  バックアップは `npm run backup` と月次の自動実行が残る。
- ゲーム感想チャンネル、URL クロール用チャンネル、フォーラム・タグ・スレッドの管理。

## 残すもの

- 過去のデータ。`scene=discord:*` の議論・発話、`discord_flow_run`・`discord_message_map`・`facilitator_directives` の行、
  `data/game-feedback.db` は消さない。過去の議論は一覧・学習ビュー・キュー・人物像 API から従来どおり読める。
- 意見の点 (`opinion_scores`)。保存済みの点と、AI の同意による加点は残り、まとめと声の並び順に使う。
  置き場所は `native/src/opinion_scores/`。
- 分類器と議論の開始。`native/src/auto_discussion/` に移し、`/chat` が使う。
- Slack と、その依頼主の制限。

設定ファイルに `discord` や `discussion` が残っていても無視する。`DISCUTERE_DISCORD_*` の環境変数も読まない。
