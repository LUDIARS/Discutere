# 匿名ペルソナプール — 設計

> 状態: canonical (2026-07-13)

## 目的

Discutere は匿名 workspace として、外部で形成された人物像を議論の観点に利用する。
人格の作成やアンケート回答の収集は行わず、同一人物のデータを安定した匿名キーで束ねる。

## 責務境界

- Voluptas: 認証、アンケート、プレイログ、ペルソナ生成、個人データの管理。
- Discutere: 匿名ペルソナの取込、公開レビュー話者の仮名化、20D affect 近傍選択、議論への憑依。
- Lapilli: 両サービスで共有する固定 20D sentiment-core。
- Histrio: 公開発言由来の人物像 (代理議論の人物パック) の形成と正本 (`spec/feature/flow/proxy-debate.md` §6、2026-10-23)。
  Di は契約 (`spec/interface/proxy-persona-pack.md`) で受け取って代理議論に使うだけ。Histrio に形成層ができるまでの
  `npm run proxy:form` は仮置きのスクリプトで、常駐機能にしない。代理用の人物像は `flow_proxy_profile` に分け、
  この匿名ペルソナプール (憑依候補) には混ぜない。

Discutere に質問票生成、回答保存、回答からのペルソナ生成、ランダム合成、自己プロフィール作成を置かない。
議論を成立させるための使い捨てキャスト生成 (`src/flow/personas.ts`) は別責務なので維持する。

neco (2026-11-24)「Di の議論者はワンオフで作られた人格なので人格として扱うには不適切」「議論者のテンプレートを用意してけばいいんじゃないかな」。プールからキャストに選ばれた進行役・代理以外の参加者には、`data/debater-templates.json` の議論者テンプレートを割り当てる。セッション ID とプール ID で初期候補を決め、議論内ですべての型を使うまでは未割り当ての型を選ぶ。

Histrio へ登録・照会するのは型の `tpl-` ID。登録時に各型の脚本 ID と、主要ドライバーが分散するように選んだ Histrio のシードを渡す。セッションごとの割り当ては `flow_session_persona.debater_template_id` に記録する。実装参照は `actio:d4ddf2a8-8c2b-40b2-b8b2-0e722893d224`。

## 議論での脚本利用の確認

確認タスクは `actio:ef6c26ad-a0ed-4068-84a5-581293c5dea4`。

- 通常モードでは、プールから選ばれた議論者について `flow_session_persona.debater_template_id` の `tpl-` ID とログの `template` を照合する。
- 代理モードでは、Histrio ID を持つ Steam 代理について `script_pattern_source` とログを照合する。代理には `tpl-` ID を割り当てない。取得できた脚本は定立と応酬で推測の反応傾向として使う。
- `論述パターン (...)` の `session` は DB の `session_id` と一致する。`mode` は `normal` または `proxy`。脚本文の取得元は `histrio` または `di` で、Histrio がプロフィールで返した選定元は `profile_source` に記録する。`[histrio … profile_source=registered]` または `[histrio … profile_source=seed]` なら、Histrio の脚本文とプロフィール選定元の両方を確認できる。
- プロフィール取得に失敗した場合は、同じ `session` の「議論開始時の脚本割り当てを維持します」と、その後の同セッションの発話を確認する。カタログだけの失敗で Di の写しを使った場合、`profile_source` はプロフィールの選定元を示し、`script_pattern_source` は `di` になる。

## Voluptas 取込契約

入力は JSON 配列、または `{ "personas": [...] }` とする。

```json
{
  "user_id": "ext:voluptas:0123456789abcdef",
  "affect_vector": [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
  "vector_spec_version": 1,
  "traits": ["探索型", "協力重視"]
}
```

- `user_id` はフィールド名を維持するが、値は Voluptas の内部 SID ではない。
- Voluptas が secret HMAC で作る `ext:voluptas:<16 hex>` の仮名 ID のみ受理する。
- 表示名、メール、OAuth provider ID、raw profile は契約に含めない。
- `affect_vector` は sentiment-core v1 と同じ固定 20 次元。次元・有限値・version を入口で検証する。
- `user_id` の unique indexで upsert し、再 export は同じ人物を更新する。
- Voluptas 発話 export の同じ HMAC ID は `ext:feedback:<user_id>` として `source_speaker_id` にも結び、
  レビュー話者採用との二重登録を防ぐ。affect profile は Voluptas を正本としてレビュー集計で上書きしない。
- UI 表示名は `user_id` 自体を出さず、別の一方向 hash から `プレイヤー#xxxxxxxx` を導出する。

取込方法:

```text
npm run persona:import -- --input <voluptas-personas.json>
```

loopback 管理画面 `/api/admin/personas` から同じ JSON を選ぶこともできる。

## 公開レビュー話者

Steam / YouTube 等の公開レビューは従来どおり `source_speaker_id` で同一人物を束ねる。
外部公開 ID は内部アンカーにだけ保持し、露出面では `論者#xxxxxx` に置き換える。
これは Voluptas `user_id` と同じ「同一人物確認のための安定キー」という扱いである。

## 旧機能の移行

`flow_0023_external_persona_identity` で次を行う。

- `flow_persona.user_id` と partial unique indexを追加。
- Di が生成した `origin=generated|synthesized` を論理アーカイブし、議論候補から外す。
- Di 固有の自己嗜好表 `flow_user_affect` を削除する。

旧 migration の母数推定列は SQLite の互換性のため残すが、実装からは参照しない。
