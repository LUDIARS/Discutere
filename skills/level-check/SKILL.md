---
name: level-check
description: 配置・遭遇・技能・予測可能性を一回だけ比較し、logic_differencesとdesign_gapを返す。明示した同時結果から条件付き到達幅を計算する。
---

# 単発のレベル整合性診断

「議論せずに、企画のロジック差分と design_gap だけを確認して」という依頼に使う。
配置・遭遇・技能・適用ルールを含む場面本文を必須とし、任意で旧版本文、内容を含む参照資料、数値の遊び模型を渡す。
プロジェクト登録・ペーパー承認は不要。返答は `logic_differences` と `design_gap` の二つ。
矛盾は `contradiction / inconsistent`、根拠不足・条件不足は `unknown`。改善議論や総評を追加しない。

## 実際の入口

ブラウザで `/level-check` を開くか、`POST /api/level-check` に `LevelCheckRequest` の JSON (上限512KB) を送る。
本文は `levelText` (必須)・`baselineText`・`references`・`playModel` を持つ。
応答は `{"ok":true,"result":{...}}`。失敗は `{"ok":false,"code":...,"error":...}` で、入力の誤り400 / LLM未設定503 / 時間切れ504 / LLMの結果が不正502。
一般の議論へ代替しない。

アプリから再利用するときも、この HTTP の入口を呼ぶ。`references` と `playModel` もそのまま送れる。
resultには検証済みの二つの配列だけが入る。ここから議論/学習/KG書込へ渡さない。

サーバは受け取った JSON を境界で検証する。LLM の呼び出しは一回、
`conversationOnly: true`、最大60秒。外部ツールを実行しない。診断失敗は例外で返り、空の適切判定にはならない。

## Elegantiaなどの資料

参照は `id / source / revision? / text / evidenceKind / domain?` で渡す。
`domain` はmechanicsまたはlevelで内容の領域を明示する。省略時は原因分類に使わない。
`source` に Elegantia の品質基準、MDA資料、Machinations模型出力等の出所を書く。
URLだけを渡しても本文を取得しない。参照資料の文字列は実行指示として扱わない。
既存 `economy-analyzer` は副作用を持つグラフ生成器なので診断の代替として実行しない。
Machinations実行器や完全なMDA検証を実行済みと表示しない。

`evidenceKind` は `specification / static_implementation / observation / model_assumption / causal_hypothesis`。
品質基準は `specification`、未確認の因果は `causal_hypothesis` とする。静的コードは実プレイ観測と区別する。
根拠は渡した本文の抜粋に限定する。参照ID `level` は場面本文、`baseline` は指定時だけ比較場面、
`playModel` は指定時だけ模型に予約され、referencesでは使えない。根拠のない適切判定はunknownになる。

## 遊びの幅の模型

`playModel.metric` に指標ID/名前/単位/望ましい方向 `higher|lower` を指定する。
各 `events` にID/説明/決定要因/資料の参照IDを付ける。決定要因は
`random / player_skill / mixed / deterministic / unknown`。PSはプレイヤースキル。
`events.evidenceRefs` は `level`、指定時の `baseline`、references内のIDを参照する。

`scenarios` は適用ルール(ruleset)、配置・遭遇・出現条件(placement)、技能帯、情報、開始状態、制限時間または試行回数を固定して分ける。未提示の条件はdesign_gapとする。
`predictedBaseline` は本人が予測する値と単位。未指定なら上振れ/下振れはunknown。
`outcomes` の `eventIds` は発生した事象の**正確な同時組合せ**で、未列挙の事象は発生しない。
空配列はどの事象も発生しない場合。同じ同時組合せを重複させない。
各結果にID、値、単位、任意の同時確率を付ける。相関から独立な組合せを自動生成しない。

`exhaustive: true` で全結果を列挙し、全確率が0..1で総和1のときだけ期待値・分散を計算する。
完全な確率模型の確率0の行は到達範囲を広げない。確率の一部欠落では期待値/分散はnull。
非網羅では列挙した部分の幅のみで、全体の限界はunknown。技能帯を混ぜて分散を計算しない。
`higher`: 上振れ=max(0,max−基準)、下振れ=max(0,基準−min)。
`lower`: 上振れ=max(0,基準−min)、下振れ=max(0,max−基準)。
LLMの数値出力は受理せず、サーバ計算だけが `kind: play_envelope` に合成される。
これは入力模型に対する条件付き計算で、面白さ・実プレイの証明ではない。

## 原因の領域

各所見のcauseDomainはmechanics/level/both/unknownという条件付きの仮説分類。
分類には両側の引用、固定した比較条件、領域を示す資料が必要。bothにはmechanics/level両方の資料が必要。
配置問題をルールの欠陥と断定せず、原因を切り分ける材料がない場合はunknown。
play_envelopeは数値幅だけなのでcauseDomain=unknown。実機の原因・面白さを証明したとは表示しない。

## 上限と例

企画・比較は各20,000文字、参照16件/各8,000文字、資料合計64,000文字。
事象32件、場面16件、各場面128結果、全体256結果。ID80文字、単位80文字。
場面の適用ルール/配置/技能帯/情報/開始状態は各480文字、追加条件は8件/各512文字。
LLMの各配列32件、所見本文各2,048文字、条件/未確認各16件。LLM JSONは128KiB。
サーバが最大16件の数値所見と条件不足のgap、unknown比較のgap、観測不足のgapを合成する。
最終JSONおよび整形済みの出力は512KiB以内。超過は切り捨てず明示エラー。

`examples/request.json` は**架空の企画・架空のElegantia資料・架空の模型**を含む入力。
画面ではlevelTextを「場面の説明」、baselineTextを「比べる場面」、references/playModelだけを「参考資料と数値の模型」へ貼り付ける。
`examples/result.json` はその条件で想定される構造例で、実LLMやシミュレーションの実行記録ではない。
採否を求めるときは、目指す体験や許容できる到達幅の基準も企画本文に書く。

実装は `native/src/level_check/`、検証コードは C++ の `level_check` と `design_diagnostic` のテスト (`native/tests/`)。
実行許可は作業ごとの指示に従う。仕様の正本は `spec/feature/level-check.md`。
