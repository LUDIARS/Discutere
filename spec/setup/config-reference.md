# 設定リファレンス (config / env 全キー)

Discutere の全設定キーの正本。用途別の手順は [README.md](README.md) の各ガイドへ。

## 解決順序

```
default < discutere.config.json < env
```

- config ファイルパスは env `DISCUTERE_CONFIG` で変更可 (既定 `./discutere.config.json`)。
- 実装は [`src/config.ts`](../../src/config.ts) の単一 typed config。
- 雛形は [`discutere.config.example.json`](../../discutere.config.example.json)。
- **秘密情報 (botToken / anthropicApiKey / AWS 鍵) は Excubitor Vault で管理し、起動時に env へ注入する**。
- 非秘密の運用環境変数は `excubitor.catalog.yaml` の `env` に置く。
- Ex 内の優先順は topology < catalog env < 暗号化 runtime config < Vault。
- `.env` 生成・読込、Infisical 接続は行わない。必須設定の欠落は既存の startup guard と利用機能の入口で拒否する。

## server

| config | env | 既定 | 説明 |
|---|---|---|---|
| `server.port` | `BACKEND_PORT` | `3110` | HTTP (admin / dashboard / queue) port。3100 は Nuntius backend と衝突するため 3110 |
| `server.frontendUrl` | `FRONTEND_URL` | `http://localhost:5174` | CORS 許可 origin |
| `workspace` | `DISCATIER_WORKSPACE` | `knowledge` | 匿名議論 workspace (= KG 集約単位) |

## discatier (Core KG)

| config | env | 既定 | 説明 |
|---|---|---|---|
| `discatier.kuzuPath` | `DISCATIER_KUZU_PATH` | adapter 既定 | Discatier Core KG のパス |

## personaEngine (自走の安全弁)

| config | env | 既定 | 説明 |
|---|---|---|---|
| `personaEngine.dbPath` | `DISCUTERE_PERSONA_ENGINE_DB` | `./data/persona-engine.db` | engine の SQLite |
| `personaEngine.maxFiresPerSession` | `PERSONA_ENGINE_MAX_FIRES_PER_SESSION` | `20` | session 総発火上限 |
| `personaEngine.maxFiresPerRule` | `PERSONA_ENGINE_MAX_FIRES_PER_RULE` | `5` | 同一 rule 発火上限 |
| `personaEngine.tickMs` | `PERSONA_ENGINE_TICK_MS` | `5000` | engine tick 周期 |
| `personaEngine.bridgePollMs` | `PERSONA_ENGINE_BRIDGE_POLL_MS` | `2000` | events polling 周期 |

→ 詳細は [llm.md](llm.md)。

## llm

| config | env | 既定 | 説明 |
|---|---|---|---|
| `llm.backend` | `LLM_BACKEND` | `anthropic` | `anthropic` / `claude-cli` / `mock` |
| `llm.anthropicApiKey` | `ANTHROPIC_API_KEY` | — | anthropic backend 用 |
| `llm.model` | `ANTHROPIC_MODEL` | client 既定 (Haiku) | モデル ID |
| `llm.claudeCliTimeoutMs` | `CLAUDE_CLI_TIMEOUT_MS` | `120000` | claude-cli の応答 timeout |
| `llm.gitBashPath` | `CLAUDE_CODE_GIT_BASH_PATH` | — | **Windows + claude-cli で必須** |

→ 詳細は [llm.md](llm.md)。

## discord

| config | env | 既定 | 説明 |
|---|---|---|---|
| `discord.botToken` | `DISCUTERE_DISCORD_BOT_TOKEN` | — | Gateway 接続 (空なら skip) |
| `discord.applicationId` | `DISCUTERE_DISCORD_APPLICATION_ID` | 自動解決 | slash 自動登録 |
| `discord.guildIds` | `DISCUTERE_DISCORD_GUILD_IDS` (カンマ区切り) | `[]` | 運用 guild 群 |
| `discord.guildId` (後方互換) | `DISCUTERE_DISCORD_GUILD_ID` | — | 旧 単数。`guildIds` に統合 |
| `discord.adminIds` | `DISCUTERE_DISCORD_ADMIN_IDS` (カンマ区切り) | `[]` | admin slash 認可 (空=全 deny) |
| `discord.discussionChannelIds` | `DISCUTERE_DISCORD_DISCUSSION_CHANNELS` (カンマ区切り) | `[]` | 平文取り込み ch (空=取り込まない) |

→ 詳細は [discord.md](discord.md) / [multi-server.md](multi-server.md)。

## opinionSurvey (Di 2.0 アンケート型の意見分析)

| キー | env | 既定 | 説明 |
|---|---|---|---|
| `opinionSurvey.enabled` | `DISCUTERE_OPINION_SURVEY_ENABLED` | `true` | `/survey` の画面と API を出すか。従来の議論には影響しない |
| `opinionSurvey.model` | `DISCUTERE_OPINION_SURVEY_MODEL` | 空 | 聞き取りに使うモデル。空なら議論と同じ |
| `opinionSurvey.maxVoices` | `DISCUTERE_OPINION_SURVEY_MAX_VOICES` | `120` | 1 回の調査で読む感想の目安 (0..400)。貼り付けた感想は 200 件まですべて使い、残りの枠を声の置き場から埋める。40 件ごとに LLM を 1 回呼ぶ |

擬似人格は `HISTRIO_URL` の Histrio から読み、つながらなければ `data/opinion-survey/` の写しを使う。

## backup (S3)

| config | env | 既定 | 説明 |
|---|---|---|---|
| `backup.enabled` | `DISCUTERE_BACKUP_ENABLED` | `false` | 月次自動の有効化 |
| `backup.bucket` | `DISCUTERE_BACKUP_BUCKET` | — | S3 bucket |
| `backup.region` | `DISCUTERE_BACKUP_REGION` / `AWS_REGION` | `ap-northeast-1` | バケットの region |
| `backup.prefix` | `DISCUTERE_BACKUP_PREFIX` | `discutere/` | key prefix |
| `backup.storageClass` | `DISCUTERE_BACKUP_STORAGE_CLASS` | `GLACIER` | ストレージクラス |
| `backup.endpoint` | `DISCUTERE_BACKUP_ENDPOINT` | — | S3 互換 (MinIO 等) |
| `backup.intervalDays` | `DISCUTERE_BACKUP_INTERVAL_DAYS` | `30` | 自動周期 (月次) |
| `backup.stateFile` | `DISCUTERE_BACKUP_STATE_FILE` | `./data/backup-state.json` | 最終実行記録 |
| (認証) | `AWS_ACCESS_KEY_ID` / `AWS_SECRET_ACCESS_KEY` | — | 未指定なら SDK 既定チェーン |

→ 詳細は [backup.md](backup.md) / [`../backup/DESIGN.md`](../backup/DESIGN.md)。

## サイドカー DB

`DATABASE_PATH` (既定 `./data/discutere.db`) は flow / facilitator-directives /
conclusion-cache 等のサイドカー表を置く SQLite。バックアップ対象に含まれる。

> 旧 Chat-to-Task (MACHINA) 系 env (`HAIKU_MODEL` / `GITHUB_TOKEN` 等) は machina 撤去
> (2026-06-28) に伴い廃止。
