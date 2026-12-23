# Di: config ファイル化 + restart-recovery

2026-05-30 / feat/ws-gateway-config-recovery

> Discord Gateway 接続の節は、接続の撤去 (`spec/feature/discord-removal.md`) に伴い削除した。

前回セッション (`session-logs/2026-05-30.md`) の「次セッション」3 件を 1 PR で実装する。
役割は議論専用 (Discatier)。Chat-to-Task は Iv へ移管済み (MACHINA 層は本 PR の対象外)。

## 2. config ファイル化

env 散在を `src/config.ts` の単一 typed config に集約。

- 読み込み優先順: **default < config ファイル < env**
  (秘密情報/CI は env で上書き可能、平常運用は JSON ファイル)。
- ファイルパス: `DISCUTERE_CONFIG` (既定 `./discutere.config.json`)。無ければ env/default。
- 例: `discutere.config.example.json`。

集約対象 (Discatier 議論系):
`server.port/frontendUrl`, `jwtSecret`, `workspace`, `discatier.kuzuPath`,
`personaEngine.{dbPath,maxFiresPerSession,maxFiresPerRule,tickMs,bridgePollMs}`,
`llm.{backend,anthropicApiKey,model,claudeCliTimeoutMs,gitBashPath}`。


LLM 構造は Memoria (`server/llm.ts`) の backend/model/bin/git_bash_path 方式を参考に
した (ただし Discutere は自前 LLMClient 実装を保持、Memoria settings DB には結合しない)。

MACHINA 系 env (HAIKU_MODEL / GITHUB_TOKEN / LUDUS_*) は Iv 移管対象のため本 config に
含めない (現状維持)。

## 3. restart-recovery

### 結論 (前回レビューの確定)
Discatier は Event Sourcing。ドメインは projection 再構築で再取得可能。
**揮発で要対処は persona-engine の per-session fire counter のみ** (`engine.ts` の
`sessionFires = new Map()`)。`last_fired_at` (cooldown) は既に rules テーブルに永続化
されているので再起動耐性あり。Redis 不要・SQLite で完結。

### 実装
- `sessionFires: Map<sessionId, Map<ruleId, count>>` を `SessionFireStore` interface に抽象化。
  - `InMemorySessionFireStore` (既定 / テスト用、従来挙動)。
  - `SqliteSessionFireStore` (本番)、新テーブル `session_rule_fires(session_id, rule_id, count)`。
- migration `pe_0002_session_fires` を追加 ([[feedback_sqlite_create_index_after_alter]] に従い
  INDEX は CREATE TABLE と同 exec で OK・新規テーブルなので ALTER 順序問題なし)。
- `createPersonaEngine` が同一 db で `SqliteSessionFireStore` を配線。
- 効果: 再起動しても session 内の総発火/ルール別発火カウントが復元され、safety cap
  (`maxFiresPerSession` / `maxFiresPerRulePerSession`) が再起動越しに効く。
  `resetSession` (議論クローズ) で DB 行も削除。

## テスト
- `tests/persona-engine/session-fire-store.test.ts` — in-memory / sqlite 両 store の
  increment/total/ruleCount/reset + **再起動再現** (同 db で新 store を作って復元確認)。
