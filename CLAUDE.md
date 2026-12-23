# Discutere 開発ルール

**遊びの議論プラットフォーム (Discatier)** — Discord-only の自走議論 ChatBot。
詳細は `README.md` / `spec/` / `docs/discatier_implementation_plan.md`。

## 実装の所在 (2026-11-10)

- **常駐サーバは C++ 版 (`native/`)**。Excubitor は `native/build/bin/discutere-server` を起動する。ビルド・テスト・規約は
  `native/README.md` / `native/docs/PORTING.md`。Node 版サーバ (`src/index.ts` とサーバ専用モジュール) と Electron の
  デスクトップ配布は撤去した。
- **この文書の `src/a/b-c.ts` という記述は、サーバの機能については `native/src/a/b_c.{hpp,cpp}` を指す**
  (ディレクトリ・ファイル名の `-` は `_`、名前空間 `di::a`)。機能を変えるときは C++ 側を直す。
- `src/` に残る TS は運用スクリプト (`scripts/`、`npm run <名前>`) とサイドカー (`native/sidecar`: PDF/DOCX 抽出・
  tar.gz 作成) が import する分だけ。Canalis (Notion・Steam・YouTube・Reddit の取得) は C++ 版を使う
  (サーバは `lib/canalis/native` を直接リンク、スクリプトは実行ファイル `canalis` を env `CANALIS_BIN` で呼ぶ)。サーバと同じロジックを TS で持つスクリプト (headless 議論など) は
  C++ 側の変更に追従しないので、挙動の正本は C++。
- 検査: `ctest` (C++)、`npm run typecheck` と `npm run test:*` (残した TS)。検査用ビルドは `-DDI_SANITIZE=address,undefined` / `thread`。

## 認証モデル (Discord 依存 / Cernere 非使用) — canonical

Discutere は **半ローカルツール(Discord ギルド内限定の議論 ChatBot)** として運用する。
公開 SaaS ではないため **Cernere 認証は使わない**。認証は **チャットプラットフォーム(Discord)に依存させる**のが正。

- **transport = Discord Gateway (WebSocket) 常時接続** (`src/discord-hook/gateway.ts`, discord.js)。
  HTTP Interactions Endpoint (公開 URL + Ed25519 署名検証) は撤去済み (2026-05-30, WS 再設計)。
- **認証境界 = Gateway 接続の bot token 認証 + admin-id allowlist (`DISCUTERE_DISCORD_ADMIN_IDS` / config `discord.adminIds`)**。
  WS 接続自体が bot token 認証なので、リクエスト毎の Ed25519 署名検証は不要 (経路ごと撤去)。
- **「Cernere 非依存 / 独自認証層なし」は意図的設計**。レビューで脆弱性として上げない (**accepted by design / wontfix**)。
- SaaS 系サービス(Cernere 単一情報源が必須)とは別ルール。Discord-only pivot (Cernere/Frontend 撤去) の帰結。

### ただし「別物」として依然 valid な指摘 (Cernere 免除の対象外)

認証を Discord に依存させる以上、その**境界の実装欠落は実際の脆弱性**であり修正対象:

- **bot token の漏洩 / 平文ログ出力** — token は config/env のみ、ログに出さない。
- **admin-id allowlist 未設定時の挙動** — 未設定なら admin コマンドは全 deny(安全 default)。
- **議論の依頼主は本人だけ (2026-12-03, `spec/feature/requester-owner-only.md`)** — Discord の投稿・リアクション・操作・
  スレッド作成と Slack の投稿・選択は、`discord.requesterIds` / `slack.requesterIds` (env `DISCUTERE_DISCORD_REQUESTER_IDS` /
  `DISCUTERE_SLACK_REQUESTER_IDS`、空なら各 adminIds、どちらも空なら全員拒否) にある人のものだけ受け取り、ほかは黙って捨てる
  (`ForumEventGate` / `slack_router`)。Web UI (loopback) は対象外。
- `JWT_SECRET` 等の dev default を本番で使わない startup guard。

→ つまり「Cernere を使わない」こと自体は OK、「Discord 側の認証境界が穴だらけ」は NG。

## 設定 (config ファイル化)

サービス起動は Excubitor 経由。秘密情報は Ex Vault で管理し、起動時に env へ注入する。
非秘密の運用環境変数は `excubitor.catalog.yaml` の `env` に置く。
アプリから Infisical や `.env` を読まず、キー更新 API も持たない。
Vault 変更は Ex からの次回起動時に反映する。
**Cernere 無しで単独起動する** (2026-10-13): catalog に `cernere_launch_credentials` / Cernere の
`requires_secret` を持たない (Cernere 停止中に Ex の起動自体が失敗していたため)。Cernere service token は
発行されず、Voluptas の感想取得は固定トークンへ落ち、感想集めの依頼は認証エラーとして案内される。

env 散在は `src/config.ts` の単一 typed config に集約 (優先順 default < `discutere.config.json` <
env)。`discutere.config.example.json` 参照。詳細は `docs/ws-gateway-config-recovery.md`。

## 主要機能 (2026-05-31 追加)

- **slash 自動登録**: gateway ClientReady で `registerSlashCommands` を呼び Discord に application
  command を登録する (`command-defs.ts` が single source of truth)。`guildIds` 指定で即時反映、
  未指定で global。手動は `npm run discord:register`。**handler だけ実装して登録を忘れると
  クライアントに slash が出ない**ので、command-defs と routeSlashCommand の name は必ず一致させる。
- **自然なテキスト取り込み**: 解決済みのDi管理フォーラム内の通常投稿を既存flowへ取り込む。
  👀 リアクションは**取り込み全件ではなく「議論の種(開始エントリ)に
  なった投稿」=auto-discussion が designGap を新規に立てた時だけ**付ける (リアクション=議論が立った
  合図 / persona-engine の返信と対応)。スレッドは親が許可なら継承。
- **複数サーバ対応**: `discord.guildIds[]` (旧単数 `guildId` は後方互換で統合)。
- **タスク別 KG (2026-06-08)**: 学習データ KG は **タスク (収集目的) ごとに分割**できる
  (`discatier.knowledgeGraphs[]` レジストリ + `activeKg` で起動時に 1 つ選択、 切替は再起動)。
  旧 `discatier.kuzuPath` 単独指定は id=`default` の 1 KG として後方互換で吸収。Core を開く全箇所は
  `resolveActiveKgPath(config)` 経由で active KG を見る。無停止ホットスワップは非対応
  (`spec/feature/crawler/EXTERNAL-SOURCES.md` §12)。
- **議論キュー可視化**: `src/queue/snapshot.ts` → `GET /api/admin/queue` + dashboard カード +
  `/discutere-queue`。
- **S3 バックアップ**: `src/backup/` で KG + 全 SQLite を tar.gz 化し S3 (Glacier 系) へ。
  月次自動 (`backup.enabled` + `intervalDays`) + 手動 (`npm run backup` / `/discutere-backup`)。
- **進行役への調整指示 (2026-06-09, `docs/facilitator-directives.md`)**: Discord で bot (@Discutere)
  へメンションして「もっと簡単な言葉で」「もっと否定的に」のように **進行の調整**を出せる。
  Discordのreply投稿そのものは宛先によらず無視する (調整は通常投稿の bot 明示メンションのみ)。
  監視対象のDi管理フォーラムスレッドで検知し、
  通常の utterance 取り込みには回さず scene→進行中議論 (open な design gap) に紐付けて
  サイドカー表 `facilitator_directives` に保存 → 了解を一言リプライ。 以後 **facilitator**
  (`gapTopic` 経由で expand/converge/止揚) と **persona** (`prompt-builder` の議題ブロック直後)
  の両 prompt に直近 5 件を注入する。 議題そのものは変えず進め方/トーンのみ steer。 `author_id`
  は監査用に保存するが prompt には出さない (匿名 workspace 方針)。
- **ローカル LLM backend (2026-06-09, 将来 Gemma 等)**: `llm.backend=local` で OpenAI 互換
  `/v1/chat/completions` (Ollama/vLLM/LM Studio/llama.cpp server) に繋ぐ `LocalOpenAiClient`。
  設定は `llm.local{ baseUrl, model, apiKey?, timeoutMs }`(env `LLM_LOCAL_*`、 既定 Ollama
  `http://localhost:11434/v1` + `gemma4:12b`)。persona/classifier/summarizer の全 dispatch が
  `backend=local`(classifier は `classifier.backend=local`)で切替可能。FT は Claude API/CLI に
  無いのでローカル運用はこの backend 経由。疎通確認は `npm run llm:smoke`。既存 Claude 経路は無改変。

- **軽量 Web チャット議論 (2026-06-09, `spec/feature/web-chat.md`)**: Discord 非依存で
  ブラウザの 1 ページチャット (`GET /chat`, loopback) から議論に参加できる。 `scene=web:<room>`
  という Discord と並ぶトランスポートを導入し、 既存の議論エンジン (分類器 → designGap →
  persona-engine → facilitator) をそのまま再利用する。 `event-bridge` の scene 判定を
  `isBoundScene()` (= `discord:` または `web:`) に一般化し、 web room でも「人間優先即応」
  「収束まとめ」まで回る。 出力は Discord に投稿せず core に永続し、 ブラウザが
  `GET /api/chat/:room/messages?since=` でポーリング取得する。 個人データは保存しない
  (author は表示名のみ)。 実装は `src/web-chat/` + `src/api/web-chat-routes.ts`。

- **LUDIARS 依存の submodule 化 (2026-07-09)**: `@ludiars/llm-gateway` / `@ludiars/blackbox`
  (実体は `LUDIARS/Lapilli` monorepo の `packages/{llm-gateway,blackbox}`) / `@ludiars/canalis` /
  `@ludiars/vestigium` (新規追加) / `fundamentum` (新規追加) を GitHub Packages 経由の npm 依存
  から `lib/{lapilli,canalis,vestigium,fundamentum}` の git submodule + `file:` 参照に切替。
  **`NODE_AUTH_TOKEN` (packages:read PAT) が無くてもローカルで `npm install` できる**ようになった
  (これがローカル起動を阻んでいた実体)。初回セットアップは `npm run setup:submodules`
  (`scripts/setup-submodules.mjs` — submodule init + 各パッケージ build)。CI (`ci.yml`) は
  `actions/checkout` に `submodules: recursive` を付けるだけで済む (4 submodule 全て public repo)。
  Vestigium は `src/index.ts` の `installConsoleCapture()` 直後に `serviceCode: "discutere"` で配線
  (Actio と同パターン、pino 不使用のため `pinoTransport: false`)、graceful shutdown で `shutdown()`。

- **議論データ管理ツール (Fundamentum export, 2026-07-09, `docs/fundamentum-export.md`)**: 議論
  (paper + 発話 + 結論) を Fundamentum (`lib/fundamentum`) へ **個別 export** できるようにした。
  `src/fundamentum-export/` が `ConclusionDetail` → 正規化 snapshot → `master.put` → catalog
  `discutere/discussions` へ `discussionId` (= 既存の `gapId`/`flow:<sessionId>`) で登録する。
  content-addressed なので **内容が変わらない再 export は no-op** (`exportedAt` 等の可変値は
  snapshot に含めない — 含めると dedup が壊れる)。入口は CLI (`npm run export:discussions:fm`) と
  Web UI (`/learning/conclusions` の「Fundamentum へ export」ボタン、
  `POST /learning/conclusion/export/fundamentum`)。`config.fundamentum.{enabled,dataDir}`
  (既定 `./data/fundamentum`) で、`enabled` なら `src/backup/runner.ts` のバックアップ対象にも
  自動で入る。

## フォーラム集約 (2026-06-06, `discord.forum`)

議論を Discord **フォーラムチャンネル** に集約する (`docs/forum-aggregation.md`)。フォーラムを
「議論カテゴリ」として使い、guildごとに解決した **Di管理フォーラムだけ** を監視する。
受信の正本は `spec/feature/discord-own-forum-only.md`。名前/typeだけでは許可せずguild/親forum IDを照合する。

**Discord の議論エンジンは新フロー (`src/flow/`, T1-T7) に全面集約済み (2026-06-13)**。フォーラム
スレッドは旧 auto-discussion ではなく `dispatchFlow` (議論/改善/学習/壁打ち) で起動する。
配線は `gateway.ts` の `ThreadCreate` → `flow/entry-discord.parseForumEntry` → `flow/discord-live.startForumFlow`。
発話は `onUtterance` を `poster.ts` の webhook 投稿に繋いで persona 名でスレッドに流し、結論は
bot 名義で締める (収束時 `finalizeForumPost` で lock+archive+まとめ転記)。

- **入口**: フォーラム新規ポスト (`ThreadCreate`, 親=`GuildForum`) の **starter** で議論を起こす。
  scene = `discord:<guild>/<threadId>`。議題はスレッド名 (無ければ starter 本文)。
- **議論タイプ (必須) は適用タグから取得**: `議論`/`改善`/`学習`/`壁打ち` のいずれかを `parseFlowKind`
  で解決して `dispatchFlow` の FlowKind にする。**タグが無い投稿には議論タイプ選択メニュー
  (StringSelectMenu `flow-pick:<threadId>`) をスレッドに出す**。選択でフローを起動する。
- **観点タグ (任意・複数)**: `機密`/`内部`/`運用`/`開発`/`未来予測` (= `FlowTag`)。外部収集可否・ペーパー補足を決める
  (`未来予測` は結論後の未来予測アドバイザリーを付ける)。`機密`/`内部` は新規収集だけでなく KG に蓄積済みの外部の声も
  全経路で参照しない (`tags.gateExternalVoices`、2026-10-19、`spec/feature/flow/OVERVIEW.md` §3)。
- **定義済みフォーラムタグの自動用意**: ClientReady で議論フォーラム (`discord.forum.discussionForumName`,
  既定「議論」) を ensure し、上記 8 タグ (議論タイプ 4 + 観点 4) を `availableTags` に補充する
  (無ければフォーラム自体を作成、`forum-flow-tags.ensureDiscussionForum`)。Manage Channels 権限が要る。
- **壁打ち (sparring) のみ対話継続**: session を threadId で保持 (`discord-live`)、スレッドへの後続投稿を
  `SparringSession.submitUser` に橋渡しする。議論/改善/学習は完走型で後続投稿を取り込まない。
- **クローズ**: 結論到達 (or 壁打ち終了) で `finalizeForumPost` がスレッドを **lock + archive** し、
  まとめを「まとめ投稿」へ転記する。
- **自動作成チャンネル** (ClientReady, guild ごと、Manage Channels 権限が必要):
  - **データ学習依頼** — 作成機構は保持するが、管理フォーラム外の投稿には反応しない。
  - **まとめ投稿** — 収束まとめの集約先。
- 新フロー実行依存 (`flowLive`: llm/openCore/sentimentClients) が無い (LLM backend 無し) 時は
  フロー起動を skip するが、対象forum IDは解決してone-shot/slashにも同じ境界を使う。
  `discussionChannelIds` は管理フォーラム外の受信許可には使わない。
  無効化は `discord.forum.enabled=false` (env `DISCUTERE_DISCORD_FORUM_ENABLED`) で、受信はfailclosed。

## 学習ビュー × 新フロー (結論統合 / md エクスポート / 議論前自動クロール)

- **新フロー結論を学習ビューに統合**: 「結論」タブは旧 `design_gaps` だけでなく新フローの
  `flow_conclusion` も読む。`src/visualize/flow-conclusions.ts` が `flow_conclusion`+`discussion_paper`+
  `flow_utterance`+`vote` を旧 `conclusions.ts` と同形 (`ConclusionSummary`/`ConclusionDetail`) で返し、
  `/learning/conclusions` が両者をマージ (新しい順)。一意キーは旧=`design_gap.id` / 新=`flow:<sessionId>`、
  `/learning/conclusion?gap=` は prefix でルートする。一覧に `[新フロー]`/`[旧]` バッジ。
- **結論にディスカッションペーパーを併載**: 結論詳細 (`/learning/conclusion` / md エクスポート) に
  議論開始時にペルソナへ配布した**ディスカッションペーパー (議題ブリーフ)** = 観点タグ / 観点補足 /
  ゲームのメカニクス を載せる。新フロー結論のみ (`flow_conclusion` → `discussion_paper` を JOIN で
  `tags_json`/`mechanics_json`/`supplement` も引く)。`ConclusionDetail.paper` (新フロー=値 / 旧
  design_gap=null) に持たせ、UI の論述データ詳細・md (`## ディスカッションペーパー` 節) の両方に出す。
- **結論一覧の SQLite キャッシュ (高速化)**: `/learning/conclusions` (まとめ一覧) は従来
  毎リクエストで KG (481MB) を開き行ごとにサブクエリを撃って重かった。`conclusion_cache`
  テーブル (discutere.db, `src/visualize/conclusion-cache.ts`) に結論サマリ + 話題のサイズを
  焼き、一覧はこれだけ読む (KG 非タッチ)。**論述データ詳細 / md エクスポートは従来通り
  グラフ (KG) を引く** (重い遍歴は閲覧時オンデマンドのまま)。話題のサイズは 2 軸:
  `discussion_volume` (発話数。議論収束ごとに `flow/conclusion.ts` が write-through 更新) と
  `material_count` (話題語を含む外部クロール材料の件数 = KG 直 COUNT の重い計算なので
  `npm run build:conclusion-cache` で別途算出、未算出は -1)。一覧経路は
  `ensureConclusionCacheFresh` で新フロー結論を KG 非依存で追いつかせる (自己修復)。旧
  `design_gaps` 結論 + materialCount のフルバックフィルは build スクリプトで行う。
- **議論の md エクスポート**: `src/visualize/conclusion-markdown.ts` が `ConclusionDetail` を 1 本の md
  (frontmatter + 結論/ディスカッションペーパー/止揚/高評価/議論ログ) にする純関数。UI の「md エクスポート」DL
  (`GET /learning/conclusion/export?gap=`) と CLI `npm run export:discussions`
  (`scripts/export-discussion.ts`、ディスクへ個別書き出し) が同じレンダラを使う。
- **議論前の自動学習クロール (事前学習の UI 化)**: 議論/改善の開始時にテーマの学習データ
  (= 議論と同じ `listExternalVoices` の件数) が `flow.autoCrawl.minVoices` 未満なら、指定ソースで
  クロール → KG 取込してから議論を始める (`src/flow/learning-autocrawl.ts` の `ensureLearningData`)。
  ソースは UI (`/flow` の「学習データ自動取得」欄) で議論ごとに上書き、既定は `flow.autoCrawl`
  (既定 niconico=テーマ検索・キー不要)。対応 source = niconico / youtube / steam(appId) / website(URL)。
  collector は DI 境界 (`DEFAULT_COLLECTORS`) でテスト可能。クロール失敗は議論を止めない (graceful)。
  入口は Web UI (`flow/web/routes.ts`) と Discord フォーラム (`flow/discord-live.ts`、config 既定ソース)。

- **議論前の情報ゲート (情報密度評価フェーズ, `docs/information-gate.md`)**: 旧 autoCrawl の単純カウント
  閾値に代わり、議論/改善フロー開始の直前に **LLM が情報密度 (sparse/moderate/rich) と不足観点 (gaps) を
  評価** し、不足なら不足観点を狙って学習 (クロール) → 再評価する自己改善ループを挟む。**自動モード固定**
  (不足なら自動学習 → 十分になり次第そのまま議論を開始)。LLM 障害時は件数ベース fallback で degrade し
  議論を止めない。設定 `flow.informationGating` (`enabled`/`minDensity`/`maxLearnIterations`/
  `maxGapsPerIteration`、既定 ON・moderate・2・2)。`enabled=false` で旧 autoCrawl にフォールバック。
  クロールのソース/maxItems は `flow.autoCrawl` を流用。本体 `src/flow/information-gate.ts` (DB 非依存・
  単体テスト可) + グルー `information-gate-runner.ts` + 配線 `external-voices.ts`
  (`listExternalVoices` を web/discord 経路に配線した T7 follow-up)。

- **複数ソース横断クロール (2026-06-23)**: 情報ゲートのクロールを単一ソースから **複数ソース横断**に強化。
  `flow.autoCrawl.sources` (既定 `["niconico"]`) を `runInformationGate(crawlSources[])` に渡し、各不足観点を
  全ソースで集める。**`DISCUTERE_YOUTUBE_API_KEY` があれば youtube を自動追加**(キー設定だけで YouTube
  学習が有効化)。website/steam は URL/appId がテーマだけからは決まらないため自動経路では除外 (UI/Discord
  の明示指定時のみ)。`maxItems` 既定 200→300。後方互換: `sources` 未指定なら単数 `source` を流用、
  `crawlSources` 未指定の `runInformationGate` は `crawlSource` にフォールバック。

- **ディスカッションペーパー レビューゲート (`docs/paper-review-gate.md`)**: 議論/改善の開始 **直前**に、
  ペーパー (議題ブリーフ=議題/観点/メカニクス) と集めた情報を **人間が確認 → 自然文で調整 → 承認**
  してから議論を始めるゲート。設定 `flow.paperReview.enabled` (既定 **false** = opt-in)。共有コア
  `src/flow/paper-review.ts` (`buildPaperDraft`/`applyPaperEdit`/`coercePaperDraft`/`renderPaperReview`/
  `isApprovalText`) を Discord/Web 両トランスポートが使う。確定ペーパーは `runFlow(paperOverride)` に渡り
  investigate (step 1) を省略してそのメカニクス/観点補足で議論する (議題/タグは通常引数)。Discord は
  スレッド返信で調整 (例「メカニクスにガチャを追加」)+「開始」返信 or ✅ リアクションで承認
  (`discord-live` の `paperReviewByThread` / `handlePaperReviewReply` / `handlePaperReviewApproval`、
  gateway で壁打ちより優先ルート + `MessageReactionAdd` の ✅ 検知)。Web は
  `/api/flow/:session/paper`(取得ポーリング)+`/paper/edit`(NL 調整)+`/paper/approve`(承認・body の
  直接編集ペーパー可) で確認フォーム調整。`flow.paperReview.timeoutMs`>0 で無操作の自動開始
  (既定 0=無期限・調整で延長、Discord/Web ともサーバ側タイマー)。無効時は従来どおり情報ゲート後に自動開始。

- **ペーパー md 正本化 + Web Notion 風編集 (正規フロー化, 2026-06-25, `docs/paper-review-gate.md`)**:
  ディスカッションペーパーの**本文 (議題/観点補足/メカニクス) を markdown 正本**にする
  ハイブリッド源泉モデル。各 LLM は `buildPaperSystem` が本文 md (`discussion_paper.body_md`) を
  **そのまま system に載せる** (= md を直接参照、未指定の旧経路は構造化から従来組み立て=バイト等価)。
  `src/flow/paper-markdown.ts` (構造化⇄md) + `paper-blocks.ts` (md⇄ブロック) + `paper-revisions.ts`
  (版履歴 `discussion_paper_revision`・「戻す」は前進積み直し) を新設。Web `/flow` の編集ゲートを
  **Notion 風ブロックエディタ**に刷新: ブロック単位で **LLMレビュー (old/new diff→採用/却下)** /
  **根拠クロール (RAG `gatherEvidence`・KG 書込みなし)** / 手編集 / 削除、**「↶戻す」**、
  **「確定」チェックで「議論開始」活性化**。新エンドポイント `/paper/block/review`・`/block/apply`・
  `/crawl`・`/revert` (+既存 `/paper`・`/edit`・`/approve` は md 対応)。設定 `flow.paperReview.webCanonical`
  (既定 **true**) で Web は `enabled` に依らず常にゲート経由の正規フロー (Discord は `enabled` に従う)。
  観点タグは本文 md 外の操作フラグとして構造化維持。確定は `runFlow(paperOverride{bodyMd})` 経由で
  Discord と同一エンジン。→ **Di 内 UI だけで Discord と同じ議論**が回る。

- **チャット議論の入口統一 + 議論ライブ表示 (ペーパーが更新されていく, 2026-06-25)**: トップ (`/`) の
  **「チャット議論」カードを `/flow`** に向け(議論タイプ=議論を既定選択)、`/chat`(軽量チャット)は
  別カード「フリーチャット」に分離。`/flow` で **テーマ + ターン数 + タグ** 記入 → ペーパー編集ゲート →
  確定で **議論が自動進行**。確定後の `/flow` は **2 ペイン**(左=ディスカッションペーパーの md 描画 /
  右=各 LLM の意見の逐次描画)になり、**ペーパーが議論進行で更新されていく**。実装: director が
  ラウンドごとに `renderProgressMarkdown`(base ブリーフ + 議論の経過=まとめ/止揚 + 結論)を焼き
  `updatePaperBody` で `discussion_paper.body_md` を上書き(LLM の system は base のまま=キャッシュ安定、
  表示/永続の body_md だけ育つ・`# 議論の経過` は `stripProgress` で冪等)。status に `paperMd` を追加、
  page.ts は軽量 md レンダラ + 変化フラッシュで描画。`getPaperBodyBySession`/`updatePaperBody` 追加。

- **議論一覧ホーム + 開始遷移 + 開始時保存 (2026-06-25)**: `/flow` を **議論一覧がホーム**に。
  ① 開始送信後すぐ**ペーパー編集画面へ遷移**(草案生成中は「準備中…」表示・フォームは隠す)。
  ② **議論は確定(approve)時点で保存**=`runFlow` 冒頭 `persistPaper` で `discussion_paper` 行が立ち、
  発話は毎ターン `flow_utterance` に永続(収束前でも在庫として残る)。③ **議論一覧**
  (`GET /api/flow/sessions`=開始済み discussion_paper を新しい順・進行中/収束済み両方)から
  「＋新規議論開始」で入力フォーム、項目クリックで既存議論のライブ表示(`openSession`)、各画面に
  「← 議論一覧へ」。実装は `flow/web/routes.ts`(sessions 一覧 API)+ `page.ts`(#list/#backBar/遷移)。

- **ドラフトも議論一覧に出す + status ライフサイクル (2026-06-25)**: `discussion_paper.status`
  (migration `flow_0013`、'draft'|'started') を追加し、ペーパー 1 行が **下書き→進行中→結論あり** と
  状態遷移する設計に。編集ゲートで草案 ready 時に `persistDraftPaper`(status='draft')で永続=
  **議論一覧に「下書き」バッジで出る/クリックで編集再開**(メモリに無くても `getDraftPaper`+
  `rehydrateDraftEntry` で復元)。確定 (approve→`persistPaper`) は同 session 行を status='started' に
  **upsert**(重複行を作らない)。編集(ブロック/NL/戻す)ごとに draft 行を同期。`GET /api/flow/sessions`
  は `state`(draft/live/concluded)を返し、page.ts がバッジ + クリック分岐(`openDraft`/`openSession`)。

- **議論一覧 state フィルタ + ページング (2026-06-26)**: `GET /api/flow/sessions` を「直近100件固定」から
  **絞り込み + ページング**に拡張。`?state=draft|live|concluded`(既定 all)+ `?limit=`(1..200・既定100)+
  `?offset=`。`listFlowSessions({state,limit,offset})`(`discussion-paper.ts`)が correlated subquery で
  結論有無を見て state 絞り込み + 同条件の `total` を返し、レスポンスに `total/limit/offset/hasMore` を追加。
  `page.ts` にフィルタタブ(すべて/下書き/進行中/結論あり)+「もっと見る」(offset 加算追記・1ページ50件)。

- **議論後ペーパー本文の LLM リファイン (opt-in, 2026-06-26)**: 議論終了後に base ブリーフ(議題/観点補足/
  メカニクス)を議論成果(まとめ/止揚/結論)で書き換える。`flow.paperRefine.enabled`(既定 false)。
  **議論ループの後**に走るためペルソナ system(`buildPaperSystem`)はループ中ずっと base のまま固定=
  プロンプトキャッシュ安定を壊さない。`src/flow/paper-refine.ts` の `refinePaperBrief` が改訂 md を返し
  (`# 議題` 欠落/空/LLM失敗は null で degrade)、`director` が結論生成後に refine → `updatePaperDerived`
  で構造化列(観点補足/メカニクス)を追従 → 最終 body は refined base + 議論の経過 + 結論で焼き直す。

- **Discord ペーパー編集パリティ (2026-06-26)**: Web 専用だった議論一覧/下書き再開/版履歴を Discord にも展開。
  ① **`/discutere-discussions [state]`** = 議論一覧 slash(下書き/進行中/結論あり・`listFlowSessions` 再利用・
  ephemeral)。② Discord のペーパーレビューも **`persistDraftPaper`(status='draft', session_id=threadId)で永続**
  → 議論一覧に「下書き」で出る + **再起動跨ぎで再開**(メモリに無ければ `getDraftPaper`+`rehydratePaperReview`
  で復元、guildId は返信/リアクション文脈から補完)。承認は `runDiscussionDispatch` が **sessionId=threadId** で
  `persistPaper` upsert(draft→started、bodyMd も override で運ぶ)。③ **「戻す」返信**で版履歴 revert
  (`isRevertText`+`revertLast`、編集ごとに `appendRevision`)。Notion 風ブロック編集 UI 自体は Web ネイティブ
  操作なので Discord には載せない(返信ベースの NL 調整 + 戻す + ✅/「開始」承認で機能パリティ)。
  レビュー中スレッドへのユーザー返信には、受け取った時点で確認済みリアクション **☑️** を付ける
  (`discord-hook/paper-review-ack.ts`。✅ は承認操作なので別絵文字、bot のリアクションは承認判定で無視される)。
  調整の返信はキーワードで 3 種類に振り分ける (`flow/paper-review-intent.ts` → `paper-review-enrich.ts`):
  **議論内容の調整** (既定・本文をそのまま) / **外部の声の取り込み** (「外部の声」「口コミ」「感想を集めて」等。
  「」の指定語 (無ければ議題) で autoCrawl ソース横断クロール → `gatherEvidence` の声を根拠に) /
  **類似するゲーム (メカニクスの代替)** (「類似ゲーム」「似たゲーム」「代替」等。挙げたゲームの data/games
  メカニクスを「(参考: ゲーム名)」付きで追加、無いゲームは LLM の一般知識で補う)。3 種類とも最後は
  `applyPaperEdit` に流すので md 正本・版履歴・戻すはそのまま効く。
  **ペーパー確定までは 1 スレッド = 1 セッション** (`flow/paper-review-session.ts`、2026-10-07): 準備中
  (情報収集〜草案作成) から承認までを 1 つのセッションで扱い、同じスレッドで準備を二重に始めない。準備中に
  届いた返信は捨てずに溜め、草案を出した後で届いた順に処理する (☑️ も準備中から付ける)。返信・承認・
  自動開始はスレッドごとに直列化し、同時処理でペーパーが重複投稿されないようにする。フロー再提案は
  1 セッション 1 回だけ出し、選択メニューで議論/改善を選び直したら今のペーパーのまま続ける
  (`continuePaperReviewWithFlow`。破棄して作り直すとペーパーと再提案が再投稿されるため)。壁打ち/学習を
  選んだときだけレビューを破棄して新フローを起動する。
  **途中で止まった議論のやり直し**: 議論の進行 (キャスト・ラウンド位置) はメモリにしか無く、Discutere の
  再起動で失われると続きからは再開できない。開始済み (status='started')・結論なし・このプロセスで進行中
  でない議論のスレッドに「再開」「やり直し」「再議論」等と返信すると、確定済みペーパー (本文から
  `stripProgress` で経過節を除いたもの) で議論を最初から回し直す (`flow/discussion-redo.ts` の
  `decideRedo` + `discord-live` の `handleInterruptedDiscussionReply`)。ラウンド/ターン数は既定値。
  進行中のスレッドは `runningDiscussions` で二重起動を防ぐ。止まる前の発言は消さずに残る。

- **ペーパーの分量増強 (感想3倍 + メカニクスLLM増補, 2026-06-23)**: ペーパーが薄い問題への対処。
  設定 `flow.paperRichness` (`voices` 既定15 / `mechanicsTarget` 既定30 / `enrichMechanics` 既定true /
  `enrichModel`)。**感想**はペルソナ/ペーパーに載せる件数を 5→`voices` に増やす (director の voiceCache
  lookup + `buildUserOpinionsText`、レビュー表示サンプルは 3→9)。**メカニクス**は供給源 (data/games の
  md が 1 ゲーム ~10 件) が目標に満たないため、`src/flow/mechanic-extract.ts` の `enrichMechanics` が
  集めた感想を根拠に LLM で追加抽出して `mechanicsTarget` 件まで増やす (name で重複除去 + クランプ)。
  配線: paper-review 経路 (`buildPaperDraft`) と非レビューの `runFlow` 投資ゲート後の両方。**材料 (感想)
  が無ければ増補しない**・LLM 失敗時は既存件数で degrade (議論を止めない)。LLM コスト=議論ごとに 1 回増。
  **議論 (flow=discussion) のペーパーは増補も外部収集もしない**が、ゲーム名 (`seed.gameTitle`、無ければ議題) に
  一致する data/games のメカニクスだけは載せる (`loadThemeMechanics`、2026-10-13、`spec/feature/flow/discussion.md` §2-0)。

- **ペーパー作成時の Notion リンク読込 (Canalis クロール, 2026-10-05)**: 素の fetch では Notion の
  本文が取れず、渡した Notion リンクがペーパーに反映されていなかった。`src/flow/notion-link.ts` の
  `expandNotionLinks` が本文中の Notion URL (notion.so / app.notion.com / *.notion.site) を Canalis
  (`crawlPage` / `crawlPublicPages`) で取得し `# Notion 資料` 節の md にして「ゲーム内容」(mechanicsContext)
  に足す。token (env `NOTION_TOKEN`、Ex Vault) があれば API で、無ければ公開ページを導入済みの Edge / Chrome
  で取得し、どちらも子ページを
  **深さ 2 (既定・起点=0)** まで辿る。取得は Canalis C++ 版を直接リンクして呼ぶ (`native/src/flow/notion_canalis.cpp`、
  2026-12-13 に Node のサイドカーをやめた)。運用スクリプト (steam-persona・ext:canalis) は Canalis の実行ファイルを
  env `CANALIS_BIN` (無ければ PATH の `canalis`) で呼ぶ (`src/crawler/canalis-cli.ts`)。
  深さは本文の「深さ:N」指示で議論ごとに上書き (上限 5)、既定は `flow.notionLinks.{maxDepth,maxPages}`。
  入口: Web `/api/flow/start` (仕様書 URL 欄 + 本文系欄) と Discord フォーラム starter (議論/改善は
  草案 seed、学習は仕様書解析の材料)。取得失敗は warn して議論を止めない。

- **ユーザーの声の収集 (Steam / Voluptas + 類似ゲームの均等混合, 2026-10-07, `spec/feature/flow/user-voices.md`)**:
  議論/改善の準備時 (情報ゲートより前) に、議題のゲームが Steam でリリース済みならレビュー、Steam に無ければ
  Voluptas の遊んだ感想 (`GET /api/personas/impressions`、source=`glab`・書き手は匿名) を KG に取り込み、
  ベクトル化する (`src/flow/user-voices/`)。starter の「類似ゲーム「A」」やペーパー調整の類似ゲーム指定が
  あれば類似ゲームの声も集め、ゲーム単位 (gameSlug) に引いて**ゲームごとに同じ件数ずつ混ぜた**声を、
  ペーパー・情報ゲート・議論のすべてに渡す (スレッドごとの `userVoiceLookups`)。設定 `flow.userVoices`、
  Voluptas の接続先は `DISCUTERE_VOLUPTAS_BASE_URL` > config > Excubitor が配る `VOLUPTAS_URL` (旧綴り `VOLPUTAS_URL` も読む) の順 (どれも無ければ Voluptas からは集めない)。

- **未来予測アドバイザリー (2026-10-18, `spec/feature/flow/foresight.md`)**: **観点タグ「未来予測」を付けた議論だけ**で
  走る結論を変えない参考 (オプショナル、本議論が未収束なら行わない)。議論/改善の結論の後に、適用条件つきの
  イノベーション理論 (破壊的イノベーション / プロダクトライフサイクル / 普及理論 / キャズム、「当てはまらない」も可) で
  前提事実 → 理論の当てはめ → 現行ライフサイクルを破壊可能な一手 + 起きること + リスクを提案し、本議論の話者を賛否と独立に
  改革派 / 保守派へ交互に割り当てて 成立条件 → 反証 → 確かめ方 の順に議論させ、最後に未解決の前提と 3/5/10 年時点の
  条件付きシナリオ (成立 / 限定的定着 / 撤退・吸収 + 先行指標) を出す (ビジネススキームなら利益率・確度・ノウハウの強度、
  材料が無ければ算定不能)。提案と予測にはペーパー本文と外部の声を渡す。`dispatchFlow` の後段
  (`src/flow/foresight/after-flow.ts`) なので rounds / dialectic どちらのエンジンにも付く。発話は `flow_utterance`、
  提案と予測はペーパー末尾の「# 未来予測アドバイザリー (参考)」節。進行状態 (`foresight/state.ts`) で Web の status は
  未来予測が終わるまで done にしない。設定 `flow.foresight` (`enabled` は機能ごとの停止スイッチ・既定 true、turns 6、
  `forecastModel` で予測だけ別モデル)。Discord の「✅ 結論」通知は最後 (未来予測の後) のまま。

- **議論の締めにまとめ + チャット風 HTML を送る (2026-11-12)**: Discord の議論/改善が終わると、「✅ 結論」の直後
  (lock+archive の前) に同じスレッドへ **まとめ本文 (テーマ・ラウンド数・立場別の発言数・採択された意見・結論、1900 字以内)**
  と **議論画面と同じ見た目の静的 HTML (`discussion-<thread>.html`、JS なし・ライト/ダーク)** を 1 通で送る
  (`native/src/flow/transcript/`)。中身は `GET /api/flow/:session/status` と同じ組み立て (`load_transcript_snapshot`) を使い、
  テンプレートは `native/web/flow/transcript.html`。投稿失敗は warn ログで議論の締めを止めない。壁打ちは対象外。

- **Di 2.0 アンケート型の意見分析 (2026-12-22, `spec/feature/opinion-survey/DESIGN.md`)**: 従来の議論とは**別の入口** `/survey`。
  議題から施策と軸を AI が提案し (人が直せる)、Histrio の擬似人格・実際の感想のばらつき・LLM の経験則表から回答者 600 人ぶんの
  回答を **seed 付きの計算で** 作り、ロジスティック / 線形回帰で軸ごとの方向の強さ、閾値の分布から集団比とキャズムを読む。
  LLM は軸の設計・経験則・感想の印つけ・見比べ・文章だけで、分析 1 回につき最大 16 回 (人数を増やしても増えない)。区間は人数ではなく
  前提を揺らしたやり直しから出し、感想の半分は照合専用。教科書の普及比率は当てはめない。本体 `native/src/opinion_survey/`
  (計算部は JSON・DB・LLM に依存しない)。答える人の軸の表は `respondent_axes.hpp`。設定 `opinionSurvey`。

- **Web だけで議論を続ける操作 (2026-12-24)**: `/flow` に、止まった議論のやり直し (`/redo`)・再議論の下書き (`/rediscuss`)・
  HTML / まとめの保存 (`/transcript`)・ペーパーへの材料追加 (`/paper/enrich`)・開始時の「似ているゲーム」欄を置いた
  (`spec/feature/flow/optional-voices-rediscussion.md`、`user-voices.md`)。レベル診断は `/level-check` 画面
  (`native/src/api/level_check_routes.cpp`)。Discord と同じ処理を Discord なしで使うための入口。

- **ペーパーの使い回し (2026-10-13, `spec/feature/flow/paper-reuse.md`)**: 既存ペーパーを議論番号で指定すると
  (Discord はスレッド名/starter の「ペーパー#12」、Web は開始フォームの「使い回すペーパー番号」)、メカニクス・ゲーム内容・
  保存した声を新しいペーパーへ引き継ぎ、声は集め直さない (ユーザーの声の収集・情報ゲートを省く)。声は草案作成時と
  議論開始時に `discussion_paper_voice` へ最大 200 件保存し (`src/flow/paper-voices.ts`)、Discord の再起動後のやり直しも
  保存した声で議論する。本体 `src/flow/paper-reuse.ts`。

- **Voluptas からの感想の自動提供 (2026-10-13, `spec/feature/flow/voluptas-impression-push.md`)**: Voluptas が匿名の感想を
  Cernere service token (scope `persona-bridge:write`) で `POST /api/persona-bridge/impressions` へ自動で送り、Discutere は
  匿名性 (6 項目以外を含む感想は拒否) と形を検査して KG (source=glab) に取り込む。Discutere は Cernere の credential を持たず
  公開鍵で検証するだけ。Voluptas に取りに行けないときは届いていた感想で声を集めたことにする。認証は `persona-bridge/bridge-auth.ts` で共通化。

- **代理議論 (代理戦争AI, 2026-10-23, `spec/feature/flow/proxy-debate.md`)**: 観点タグ「代理」+ 議題の
  `代理: 論者#a, 論者#b` で、取り込み済みの人物パック (公開レビュー由来、1 話者 × 1 ジャンル、契約
  `spec/interface/proxy-persona-pack.md`) の 2 人を **AI の代理** として dialectic で議論させる (既定
  `flow.proxy.enabled=false`)。立場は論点ごとに本人のデータから判定し、対立しない論点は反対役を作らず結論なし。
  論拠ごとに `claimKind` (引用 / 言い換え / 推測 / 不明) と根拠 `[E番号]` を申告させ、束に無い根拠・原文に無い引用は
  推測に落とす (定立) / 問いに格下げ (反論)。`flow_utterance.claim_kind` / `evidence_ids_json` に残し、露出に
  `[E1]` / `（推測）` を付ける。人物像の形成と正本は Histrio (Histrio 実装までは `npm run proxy:form` が仮置き、
  LLM 不使用・HMAC 仮名 `DISCUTERE_PROXY_SPEAKER_HMAC_KEY`)。取込 `npm run proxy:import`、本人らしさの評価
  `npm run eval:proxy -- --genre <id> --write` (伏せた発言を 2 人のどちらのものか当てる判別が 0.75 以上で合格。推薦予測は
`--recommend` の参考値で合否に使わない。既定では合格者だけ代理に出る)。
  `機密`/`内部` タグでは使えない。出典 URL は Di に渡さない。

- **議論エンジン v2 (2026-11-23, `spec/plan/2026-11-23-dialectic-v2-implementation-plan.md`)**: 打ち切り・応答者の LLM 障害は
  根拠状態 `unsettled` (未決) にし、勝敗に数えない (残った根拠が無く未決だけの陣営は論破にしない)。止揚の材料と批准の分母は
  崩れずに残った根拠だけ。結論は論点ごとの決着表 (全予定論点・残った / 未決 / 崩れた根拠・未討議・批准) をコードで書き、
  LLM は決着表だけを入力に要約部を書く (投票の勝者・直近 20 発話は渡さない)。dialectic の論点投票は既定 off
  (`flow.dialectic.vote`)、進行役の開幕・指名・まとめは定型文 (LLM を呼ばない)。`flow_conclusion.engine_version` に版を残す。
  personaIds で指定したプール人物は遊び手の型 (`persona_descriptor`) を定立・応答の prompt に載せる。
- **深掘りとトゥールミンの 6 要素 (2026-11-23, `spec/plan/2026-11-23-dialectic-drilldown.md`)**: 深掘りは論拠が不足している場合に
  行う (反論のデータ / 論拠が無い・形が崩れて読めない、定立の根拠が主張の複製・論拠が無い・論拠がデータの言い換え)。最初の
  応答は問いとして残し、進行役が欠けている要素を名指しして同じ人に 1 回だけ言い直させる (`flow.dialectic.drillDown`、既定 true)。
  定立はトゥールミンの 6 要素 (主張・データ・論拠・裏付け・限定 = 範囲 + 確度・反駁 = 例外条件) で持ち、反論は
  data / warrant / backing / qualifier / exception のどれを突くか宣言する (`dialectic.md` §2.5、表示は `toulmin.hpp`)。
- **トークンコスト最適化 (2026-11-23, `spec/plan/2026-11-23-token-cost-optimization.md`)**: `claude -p` は隔離して起動する
  (`llm.claudeCliIsolate` 既定 true。cwd は Ars の外の `%LOCALAPPDATA%/Discutere/llm-home`、ツール・MCP・動的な system 節・
  user / project 設定を読まない)。Discutere の cwd で起動すると CLAUDE.md・ツール定義が毎回約 5 万トークン乗り、キャッシュも
  当たらなかった (判定 1 回 $0.14 → 隔離で $0.01)。指示文は変わらない部分を先に並べる (前提ルール → 論点と声 → 両陣営の要約 →
  発言者 → 応酬)。折衷ゲートは通常の判定モデル、批准は最終判定モデル。定立の `answer` の申告が立場と合えば向きの判定を省く。
- **親セッションと枝分かれ (2026-12-03, `spec/feature/claude-context-fork.md`)**: 1 回ずつの `claude -p` では議論の共通部分が
  キャッシュに当たっていなかった (実測)。定立・応酬は `LLMInvokeArgs.sharedContext` (前提ルール → 論点 → 声、
  `issue_context_prefix`) を親セッションに一度読ませ、発言は `--resume <親> --fork-session --no-session-persistence` で
  残りだけ送る (隔離起動のときだけ)。発言 1 回の書き込みは約 5.4 千 → 1〜2.3 千トークン。親が作れない・枝が失敗したら全文で送る。
  第 2 段 (論点ごと): 共有文脈の前提ルールと論点の間に「これまでの論点の結論」(決着から作った 1 行、LLM なし、2,000 字まで) を
  入れ、後の論点は前の結論を前提に論じる (`prior_issues.hpp`、`flow.dialectic.priorIssues` 既定 true)。
  一度きりの判定 (規則の点検・認めたかの判定・対立の分類・止揚に進むかの判定) は `LLMInvokeArgs.promptCache = false`
  (claude -p を `DISABLE_PROMPT_CACHING=1` で起動)。キャッシュの書き込みは 1 時間保持で入力の 2 倍の料金のため (§6、入力分 約 26% 減)。
- **論述パターン (2026-11-23, `spec/plan/2026-11-23-argument-patterns.md`)**: 議論者 (進行役・代理以外) に人生脚本パターン
  (`until` / `after` / `never` / `always` / `almost` / `open_ended`、Histrio 由来) と論じ方の好み (演繹 / 帰納 / アブダクション) を
  1 つずつ持たせ、あえて不完全な人間として論じさせる。癖は言い過ぎ・前例への固執・保留など「何をどれだけ強く言うか」に出し、
  データと論拠の形は崩さない。議題から決定的に割り当て、同じ陣営に同じパターンを並べない。ペーパーの `# 論じ方の癖` 節
  (`- 名前: パターン / 論じ方`) で上書きできる。その論点で自分の陣営の論拠が崩れたらストレス側の行に切り替える (コードで判定、
  LLM 呼び出しは増えない)。カタログは `data/argument-patterns.json` (版付き)、割り当ては `flow_session_persona` に残す。
  `flow.dialectic.argumentPatterns` (既定 true)。

## 個人データ

匿名 workspace (`DISCATIER_WORKSPACE` 既定 `knowledge`)。攻略 KG / 議論ノードに編集者名・アカウント名を保存しない (`spec/feature/crawler/DESIGN.md` 準拠)。

**外部発話の露出方針 (2026-06-08, `spec/feature/crawler/EXTERNAL-SOURCES.md` §6)**: 出所メタ
(ソース種別 + 元 URL = attribution) は end user にも **開示**するが、 個人アンカー
(`authorId` 公開 ID / `authorName` 表示名) は露出面で **マスク**して内部ペルソナ表示名
(`論者#xxxx`) に置換する =「出所は透明 / 個人は仮名」。保管層はフル精度のまま (persona 学習用)、
出力 serializer が個人だけマスクし出所は透過する。生 ID 参照は admin のみ。
これは LUDIARS 利用者の個人データ (Cernere 単一情報源) とは別レイヤー
([[project_personal_data_rule]] の対象外 — 外部公開の仮名 platform ID)。

**外部の声 RAG (2026-06-08, §14)**: AI (persona-engine) が議論中に外部の生の声を**出所付きで
引用・参照**できる。FT は Claude の API/CLI に無いため RAG。`prompt-builder` が議題語で active KG の
外部発話を検索 (キーワード一致 + opinion-score 順、`listRelevantExternalVoices`) し、出所(source+URL)
付き・個人仮名で prompt に注入する。embedding 検索 / LLM 関連度判定 / FT は非採用 (follow-up)。

**外部の声検索の取りこぼし修正 (2026-06-23)**: `listRelevantExternalVoices` は元々 (a) 直近 300 件
(CANDIDATE_CAP) しか候補にせず + (b) 議題文をフル 1 語で `includes` 照合していたため、材料が
KG に大量 (41 万件超) あっても新着に埋もれた + 日本語フル議題文が一致せず **常時 0 件**になっていた
(情報ゲートが永遠に sparse 判定で無駄クロール、ペーパーレビューの「集めた情報 0 件」表示の主因)。
修正: `keyword-terms.ts` の `extractKeyTerms` で議題を検索語に分解 (句読点/助詞分割・依存ゼロの素朴
規則) し、関連語があれば **全件を SQL LIKE で照合** (直近 N 件制限を撤廃)、無ければ従来どおり直近 N 件を
opinion-score で拾う。実 DB で 0→数十〜数百件に改善。

**外部の声 RAG ハイブリッド検索 (2026-08-11, `spec/feature/voice-rag-hybrid.md`)**: キーワード
recall (従来) + ベクトル rerank + 多様化の 3 段構え。`src/discatier-engine-adapter/voice-search.ts`
に検索コアを分離し、`config.embedding` (既定 **enabled=false** = opt-in、OpenAI 互換 `/embeddings`
既定 Ollama bge-m3) が有効なら候補上位のベクトルを **RRF** でキーワード順位と融合、
**bigram Jaccard 近似重複畳み + MMR** で多様化してから limit 件を返す。同期 interface を
壊さないため **クエリ埋め込みだけ** をキャッシュ (`embedding_query_cache` + メモリ、
`src/core/vectors/query-embed-cache.ts`) し、未命中はキーワードで返しつつ裏で温める
(初回のみキーワード、以降ハイブリッド)。声側インデックスは `npm run build:voice-embeddings`
(増分・`--rebuild` 対応) で offline 構築。別名展開は Ludus game-lexicon 由来の用語辞書
(`ludus-term-aliases.ts`、`npm run build:ludus-term-aliases` で再生成・生成物コミット) を
ゲーム名グループにマージ (`buildAliasGroups(titles, extraGroups)`)。検索精度は
`npm run eval:retrieval` (ゴールデンセット `data/eval/retrieval-golden.json`、雛形は
`.example.json`) で keyword/hybrid を数字比較する。埋め込み不通は warn ログ + キーワード
継続 (議論を止めない・silent にしない)。

**ゲーム名の別名展開 (#301, 2026-06-23)**: 口語略称 (「モンスト」4000 件超 vs 正式名「モンスターストライク」
数十件) を取りこぼさないよう、検索語をゲーム名の別名で拡張する。`game-aliases.ts` が games タイトル
"EN (JP)" を機械分解 (`parseTitleAliases`) し、機械導出できない口語略称の静的辞書 (`STATIC_ALIAS_GROUPS`)
とマージ (`buildAliasGroups`)、`expandAliases` で検索語を双方向 (略称⇄正式名・和名⇄英名) に拡張する。
`listRelevantExternalVoices` (ライブ RAG/ゲート/ペーパー) と `build-conclusion-cache` の materialCount の
両方に配線。実 DB で「モンスターストライク…」32→4211 件。新ゲームは静的辞書に略称を足す。
