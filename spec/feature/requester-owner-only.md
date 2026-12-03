# 議論の依頼主を本人に限る (requester-owner-only)

status: 実装 (2026-12-03, neco 指示「議論の依頼主を必ず自分にする調整を加える」)

## 1. 目的

Discutere の LLM 呼び出しは、運用者本人 (neco) の Claude サブスクリプション (`claude -p`) で動く。
Anthropic の Consumer Terms (2025-10-08 版) は「アカウントを他人に使わせない」、Claude Code の
legal-and-compliance は「利用者の代わりに定額プランの資格で要求を流さない」と定めている。
Discord / Slack の他の参加者が議論を起こし、その LLM 結果を受け取る形はこれに当たりうるため、
**議論を起こす・進める操作 (依頼) は本人だけが行える** ようにする。

他人が書いた文章を材料として読むこと (外部の声・Voluptas の感想など) は対象外。依頼主が本人なら本人の利用である。

## 2. 依頼主の判定

- 設定 `discord.requesterIds` (env `DISCUTERE_DISCORD_REQUESTER_IDS`)、`slack.requesterIds`
  (env `DISCUTERE_SLACK_REQUESTER_IDS`)。カンマ区切りの利用者 ID。
- 空なら同じプラットフォームの `adminIds` を使う。両方空なら **人からの依頼をすべて拒否** (fail closed)。
  起動時に startup-guard が警告する。
- 判定は `middleware/requester_policy` (純関数) に置き、Discord / Slack の受信境界から呼ぶ。

## 3. 境界

| 経路 | 依頼主として見る ID | 置き場所 |
|---|---|---|
| Discord フォーラムの新規ポスト (ThreadCreate) | `owner_id` (スレッドを作った人) | `ForumEventGate::on_thread_create` |
| Discord の投稿 (ペーパー調整・壁打ち・進行の調整・やり直し・各チャンネル) | `author.id` | `ForumEventGate::on_message_create` |
| Discord のリアクション (✅ 承認・👍 など) | `user_id` | `ForumEventGate::on_reaction_add` |
| Discord の slash / ボタン / 選択 / モーダル | `member.user.id`、無ければ `user.id` | `ForumEventGate::on_interaction_create` |
| Slack のスレッド開始・返信 | `event.user` | `slack_router` の `on_event` |
| Slack の選択 (block_actions) | `payload.user.id` | `slack_router` の `on_interactive` |

- bot・webhook の投稿は従来どおり門で捨てる (persona の発話は bot 名義)。
- 依頼主以外の操作は黙って捨てる (返信もしない。返信も LLM を使わないが、他人とのやり取りを増やさない)。
  捨てた数は既存の `gateRejected` に数える。
- Web UI (`/flow`・`/chat`) は loopback 限定で本人の端末からしか使えないので対象外。自動シード (autoSeed) は
  本人の設定で動く自動処理なので対象外。

## 4. 互換

- `ForumEventGate` / `SlackRouterConfig` の依頼主判定は省略可能 (`std::nullopt` = 判定しない) とし、既存の単体テストの
  組み立てを変えない。本番の組み立て (`main.cpp`) は必ず設定から判定を渡す。

## 5. 検査

- `tests/middleware/requester_policy_tests.cpp`: ID の照合・adminIds への後退・両方空で全拒否・空白の除去。
- `tests/discord_hook/forum_event_gate_tests.cpp`: 4 経路 (投稿・リアクション・操作 (guild / DM)・スレッド作成) それぞれで、
  本人は通り・他人と ID なしは捨てる。
- `tests/slack/w5r_slack_tests.cpp`: 本人以外の投稿・選択 (user の形が違うものを含む) が議論を起こさない。
