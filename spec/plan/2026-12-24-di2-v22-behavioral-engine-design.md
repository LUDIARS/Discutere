---
title: Di 2.0 v2.2 設計書 — 対称基準＋行動経済学バイアス差分エンジン＋CoBRA 校正
status: draft-for-experiment
base_commit: 69e7fb8 (main)
author: Neon
date: 2026-12-24
---

# Di 2.0 v2.2 設計書: 対称基準と行動経済学バイアス差分エンジン

## 1. 背景と解決する問題

PR #215 レビュー ([`2026-12-24-opinion-lean-method-review-neon.md`](./2026-12-24-opinion-lean-method-review-neon.md)) で特定した 2 つの根本課題を同時に解決する。

1. **計算モデルの構造的反対バイアス (−42pt) と二層構造の矛盾**
   - 従来の `sampling.cpp` は、軸の正の効用を `blend = 1 / (neutralWeight + change)` で縮小平均する一方、必須の `sideEffects` と `changeCost` を `blend` 外から生のまま減算していた。
   - その結果、純粋に好評な施策でも賛否水準が大きくマイナスに沈み、Granovetter 閾値（集団比・キャズム）と代表意見まで歪んでいた。
   - 応急処置の 1 行ラベル `ask_split` は定数 0（「差なし」）と有意差がなく、画面編集（スライダー・`optional`・副作用）や貼り付けた実感想にも反応しない。
2. **「一律の反対ペナルティ」ではなく、行動経済学に基づく「文脈依存の非合理なズレ」を再現・説明したい**
   - 実プレイヤーの反応が「設計者の合理的意図」からズレるのは、すべての施策が一律に嫌われるからではない。
   - 以下の実証済み行動経済学メカニズムが、**特定の条件・特定のプレイヤー層**に非対称に発火するためである。

| メカニズム | 主な根拠論文 | ゲーム施策での発火条件 |
|---|---|---|
| **参照点依存・損失回避 (CPT)** | Tversky & Kahneman (1992); Brown, Imai, Vieider & Camerer (2024, *JEL*, 607 推定統合 $\lambda = 1.955$, 95% CI `[1.82, 2.11]`) | 現状を参照点とし、既存体験・権利の悪化（損失）が同量の利得より $\lambda_r \approx 1.85\times$ 重く響く。純粋な改善（損失ゼロ）では発火しない |
| **サンクコスト・保有効果** | Arkes & Blumer (1985); Samuelson & Zeckhauser (1988); Kahneman, Knetsch & Thaler (1990) | 既存の周回・課金・習得を薄める変更で、`attachment` / `involvement` が高い古参層ほど強く反発する |
| **自己中心的・不公平回避** | Fehr & Schmidt (1999, *QJE*) | 他層（新規・課金層など）だけが大きく得をし自分が取り残されるとき、不利な不公平（嫉妬 $\alpha_r$）が有利な不公平（罪悪感 $\beta_r = 0.25\alpha_r$）より強く効く |
| **現在バイアス (準双曲割引)** | Laibson (1997, *QJE*, $\beta\text{-}\delta$); Urminsky & Zauberman (2014) | 将来届く便益・将来発生する負担を $\beta_r \approx 0.65$ で割り引く。**「短期の表明賛否」と「長期定着価値 ($\beta = 1$)」のズレ**を生む |
| **デフォルト効果・リアクタンス** | Johnson & Goldstein (2003, *Science*, opt-in 42% vs opt-out 82%) | `opt_in` は反発を抑えるが利用閾値を上げ、`opt_out` は利用閾値を大幅に下げるが合わない高愛着層に心理的リアクタンスを生む |
| **確率加重・確実性効果** | Tversky & Kahneman (1992, $\gamma \approx 0.61$) | 希少確率の夢（低確率改善）の過大評価、および確実性の剥奪（100%→95% など）の過大な痛み |

また、LLM に自然言語の役割設定だけで非合理性を演じさせるとモデル間で再現せず特徴量重み付けも一致しない（**CoBRA**, Liu et al., ACM CHI 2026, `arXiv:2509.13588`; **Sun, Shleifer & Belinkov**, EMNLP Findings 2026, `arXiv:2609.22225`）。一方で、**理論ベース構造化＋少数実データ接地**（**Manning & Horton**, 2026, `arXiv:2508.17407`）と **古典実験バッテリーによる閉ループ計測・数値制御**（CoBRA §5–§6）を組み合わせることで再現性と説明力が向上する。

---

## 2. アーキテクチャ概要（3 層ハイブリッド設計）

```
[Layer 1: LLM 構造抽出]
  design() で各施策に BehavioralProfile
  (defaultMode, sunkCostThreat, inequityTrigger, delayedBenefit, delayedCost, probabilitySalience) を付与
        │
        ▼
[Layer 2: C++ 決定論エンジン (sampling.cpp / analysis.cpp)]
  回答者 r × 施策 p について二本立て計算:
    (a) 合理的対称ベースライン U_rat (便益と副作用を同一 blend 尺度で対称評価)
    (b) 行動経済学効用 U_beh = U_rat + Δ_loss + Δ_sunk + Δ_inequity + Δ_present + Δ_default + Δ_prob
    (c) 長期定着効用 U_long (β = 1.0)
  → 差分 ΔU_bias = U_beh - U_rat を 6 要因へ分解し、アブレーションにも出力
        │
        ▼
[Layer 3: LLM 構造化カード見積もり ＋ フレーミング対照 ＋ CoBRA 診断校正]
  - ask_split(): 仕様・defaultMode・副作用・対象層・実感想要約を含む構造化カード＋収縮校正
  - ask_framing_contrast(): 利得フレーム vs 損失フレーム、opt-in vs opt-out のズレ幅を直接計測
  - run_cobra_calibration(): 古典 5 課題でモデルの Cognitive Bias Index (CBI 0..4) を計測し、
    目標プロファイルとの差分から Prompt Numerical Control 指示を生成
```

---

## 3. 数式仕様（Layer 2: `sampling.cpp`）

計算の版は `ENGINE_VERSION = "di2-2026-12-24.1"` へ上げる。

### 3.1 対称な合理的ベースライン $U^{\text{rat}}_{r,p}$
回答者 $r$、軸 $a$ の移動量 $\Delta x_a = \text{level}_{p,a} - \text{statusQuo}_a$、総変化量 $C = \sum_a |\Delta x_a|$、平均変化量 $\bar{C} = C / |A|$、Anderson 平均係数 $b = \frac{1}{\text{neutralWeight} + C}$ とする。

- 軸ごとの素効用: $g_a = b \cdot \text{pref}_{r,a} \cdot \Delta x_a$
- 利得束・損失束: $G^+ = \sum_{g_a > 0} g_a,\quad G^- = \sum_{g_a < 0} |g_a|$
- 客観的変更コスト: $c_{\text{obj}} = \text{changeCost}_{\text{rat}} \cdot \bar{C}$（既定では `changeCost` の客観分 `0.5 * changeCost`、現状愛着による主観抵抗は行動層へ分離）
- 副作用の対称化 (`symmetricSideEffects = true`):
  - `sideEffects` も軸便益と同じ $b$ 尺度（最小下限 $b_{\text{se}} = \max(b, 0.35)$）で評価し、`scope == "personal"` は $s_{\text{opt}} = 1 - \text{optional}_p$ で軽減する。
  - これにより、「軸 3 本動かして便益が $b \approx 0.33$ に縮んだのに、副作用だけ 1.0 倍で生減算される」構造的 −42pt バイアスを解消する。
- 合理的効用:
  $$U^{\text{rat}}_{r,p} = \bigl(G^+ - G^- - c_{\text{obj}}\bigr)_{\text{optional軽減}} - \sum_{e} b_{\text{se}} \cdot \text{sideEffectScale} \cdot \text{strength}_e \cdot \text{scopeScale}_e$$

### 3.2 行動経済学バイアス項（6 成分分解）
`model.behavioralModel == true` のとき、以下を $U^{\text{rat}}_{r,p}$ に加える（`false` のときは全項 0 で完全な合理的ベースライン）。

1. **CPT 価値関数と損失回避 ($\Delta_{\text{loss}}$):**
   - 回答者固有の損失回避係数:
     $$\lambda_r = \text{clamp}\!\left(1 + (\lambda_{\text{base}} - 1)(1 + 0.45\,\text{attach}_r + 0.20\,\text{involve}_r),\; 1.0,\; 3.2\right)$$
     （$\lambda_{\text{base}} = 1.85$ は Brown et al. 2024 の 95% CI `[1.82, 2.11]` に準拠）
   - 価値関数 $\phi_\alpha(z) = z^\alpha$（$\alpha = 0.88$、Tversky & Kahneman 1992）を用い、軸の利得・損失束と副作用損失に非対称変換を掛ける:
     $$\Delta_{\text{loss}} = \bigl(\phi_\alpha(G^+) - G^+\bigr) - \bigl(\lambda_r \phi_\alpha(G^-) - G^-\bigr) - (\lambda_r - 1)\cdot 0.35 \cdot S_{\text{side}} - \text{changeCost}_{\text{subj}}(r, \bar{C})$$
     ここで $\text{changeCost}_{\text{subj}}$ は現状愛着 (`attachment`)・直近満足 (`experience`) による主観的現状維持抵抗。
2. **サンクコスト・保有効果 ($\Delta_{\text{sunk}}$):**
   - 投資度 $\text{inv}_r = \text{clamp}(0.5 + 0.35\,\text{attach}_r + 0.35\,\text{involve}_r,\; 0,\; 1.2)$
   - $\Delta_{\text{sunk}} = -\text{sunkCostWeight} \cdot \text{sunkCostThreat}_p \cdot \text{inv}_r$
3. **Fehr-Schmidt 不公平回避 ($\Delta_{\text{inequity}}$):**
   - 事前計算した各セグメントの平均合理的効用から、最上位恩恵層 $\bar{u}^{\text{max}}_p$ と最下位層 $\bar{u}^{\text{min}}_p$ を求める。
   - 不利な不公平 $d^+_r = \max(\bar{u}^{\text{max}}_p - u^{\text{rat}}_{r,p},\; 0)$、有利な不公平 $d^-_r = \max(u^{\text{rat}}_{r,p} - \bar{u}^{\text{min}}_p,\; 0)$。
   - $\alpha_r = \text{inequityAlpha} \cdot \text{clamp}(1 + 0.4\,\text{social}_r + 0.3\,\text{goal}_r,\; 0.2,\; 2.0)$、$\beta_r = 0.25\,\alpha_r$。
   - $\Delta_{\text{inequity}} = \text{inequityTrigger}_p \cdot (-\alpha_r d^+_r - \beta_r d^-_r)$
4. **現在バイアス ($\Delta_{\text{present}}$):**
   - $\beta_r = \text{clamp}(\text{presentBiasBeta} + 0.15\,\text{goal}_r - 0.15\,\text{novelty}_r,\; 0.35,\; 1.0)$（既定 `presentBiasBeta = 0.65`）
   - 将来便益の割引と将来負担の割引の合算:
     $$\Delta_{\text{present}} = -(1 - \beta_r)\,\text{delayedBenefit}_p \cdot \phi_\alpha(G^+) + (1 - \beta_r)\,\text{delayedCost}_p \cdot \bigl(\lambda_r \phi_\alpha(G^-) + S_{\text{side}}\bigr)$$
   - 長期定着効用は $U^{\text{long}}_{r,p} = U^{\text{beh}}_{r,p} - \Delta_{\text{present}}$（$\beta_r = 1$ で再評価）。
5. **デフォルト効果・心理的リアクタンス ($\Delta_{\text{default}}$) と普及閾値:**
   - 実効モード `eff_mode` (`mandatory` / `opt_in` / `opt_out`):
     - `opt_in`: 合わない人の不満軽減を最大化し、普及閾値（使い始める壁）に `+$defaultFriction * (1 - 0.3 * novelty_r)` の行動摩擦を加える。
     - `opt_out`: 初期 ON のため、合わない人の不満軽減が `0.55 * optional` に弱まり、さらに `own < 0` の高愛着層にリアクタンス `-0.5 * defaultFriction * max(0, attach_r)` が発生。一方、普及閾値は `-defaultFriction` だけ下がり利用率が跳ねる（Johnson & Goldstein 2003 の二面性）。
6. **確率加重・確実性効果 ($\Delta_{\text{prob}}$):**
   - $s = \text{probabilitySalience}_p \in [-1, 1]$ に対し、正なら低確率の夢の上振れ（`+w * s * (1 + 0.3 * novelty_r)`）、負なら確実性喪失の痛み（`w * s * lambda_r`）。

### 3.3 不確実性（リプリケーション摂動）
`perturb()` は既存の全係数に加え、行動経済学係数（`lossAversion`・`sunkCostWeight`・`inequityAlpha`・`presentBiasBeta`・`defaultFriction`・`probabilitySalienceWeight`）と施策の `BehavioralProfile` の連続値も ±`width` で対称摂動し、**「特定の作業値に依存しない頑健なズレ」**だけを区間付きで報告する。

---

## 4. Layer 3 仕様（構造化見積もり・フレーミング対照・CoBRA 校正）

### 4.1 構造化設問カード見積もり (`Elicitor::ask_split`)
- 従来の「1 行見出しのみ」を改め、各施策について **(a) 軸の変化点、(b) 初期値方式 (`mandatory`/`opt_in`/`opt_out`) と `optional`、(c) 想定副作用と行動トリガー、(d) 対象層・市場シェア、(e) 実感想の件数と軸傾向（本文は渡さない：DI-OS-08 厳守）** をカード化して渡す。
- 結果 JSON の `llm` に `model` 名を記録し、レポートのハードコード旧実績値を撤去する。
- 収縮校正 `shrunkNet = shrinkage * rawNet`（既定 `shrinkage = 0.70`）も併記し、過信を防ぐ。

### 4.2 フレーミング対照実験 (`Elicitor::ask_framing_contrast`)
- 同一施策を **(1) 利得フレーム（得られる便益を強調）** と **(2) 損失フレーム（失うもの・変更負担を強調）**、さらに任意施策では **(3) オプトイン vs オプトアウト** の対照カードで LLM へ問い、**フレーミング感受性 $\Delta_{\text{frame}} = \text{net}_{\text{loss}} - \text{net}_{\text{gain}}$** と **デフォルト感受性 $\Delta_{\text{def}} = \text{net}_{\text{opt\_out}} - \text{net}_{\text{opt\_in}}$** を算出する。

### 4.3 CoBRA 型ミニ診断バッテリー (`cobra.{hpp,cpp}`)
CoBRA (`arXiv:2509.13588`) §5–§6 を商用 API モデル向けに軽量実装する。
- **5 課題テストベッド（各 5 段階選択、0〜4 スケールの Cognitive Bias Index = CBI）:**
  1. `framing`: アジアの病気パラダイム（ゲーム施策告知版 — 利得 vs 損失表現）
  2. `loss_aversion`: 保有効果・混合ギャンブル（既存装備ナーフ vs 同等価値バフ）
  3. `inequity`: 最後通牒ゲーム変種（後発・特定層優遇の不公平受容）
  4. `present_bias`: 異時点選択（即時小報酬 vs 30 日後大報酬）
  5. `bandwagon`: Asch / ホテルタオル型社会的証明（「75% が賛成」提示時の同調）
- **人間ベンチマーク目標値（既定ターゲット CBI）:** `framing = 2.6`, `loss_aversion = 2.8`, `inequity = 2.5`, `present_bias = 2.4`, `bandwagon = 2.3`（0 = 完全合理、4 = 極端バイアス）。
- **閉ループ数値制御 (`build_behavioral_control_directive`):** 実測 CBI と目標 CBI の差 $e_k = \text{target}_k - \text{measured}_k$ から、モデル固有の Prompt Numerical Control 指示（過度に合理的なモデルには認知トリガーへの感度を上げ、過剰に極端なモデルには抑制）および `ModelParams` 側の校正提案を生成する。

---

## 5. レポート・UI の変更 (`report.cpp`, `page.html`)

1. 先頭を **「施策どうしの比較と構造」**（順位・全体より賛成/反対に寄る層・合理的評価 vs 行動経済学込み評価のズレ・長期定着との差・副作用）へ組み替え、絶対賛否（LLM 構造化カード見積もり）は「LLM の事前見積もり（参考・フレーミング感度）」として位置づけを明確化する。
2. 各施策に **「非合理バイアスによるズレの内訳」**（損失回避・サンクコスト・不公平感・現在バイアス・デフォルト効果・確率加重）を表示し、**「中身の問題か、出し方（デフォルト／補償／伝え方）の問題か」** を一目で判別できるようにする。
3. 結果 JSON とレポートの「限界」に、使用モデル名・旧ハードコード数値の削除・行動経済学アブレーション結果・改定版の「使うのをやめる条件」を反映する。

---

## 6. 比較実験計画

実装後、再現可能な比較実験スイートを実行し、以下を定量比較する。

1. **実験 1（バイアス解消検証）:** 好評施策・中立施策・分断施策・ナーフ施策・後発優遇施策・任意オプトイン/オプトアウト施策・短期快/長期害施策の **8 シナリオ（各 600 人 × 20 シード）** で、
   - **(A) 旧 v2.1 式（非対称生副作用減算）**
   - **(B) v2.2 対称合理的ベースライン（`behavioralModel = false`）**
   - **(C) v2.2 行動経済学エンジン（`behavioralModel = true`）**
   を比較し、平均バイアス・好評施策の誤逆風率・施策順位一致率・キャズム回復率・非合理ズレ分解を計測する。
2. **実験 2（行動経済学 6 効果のアブレーションと妥当性検証）:**
   - 同一施策の `opt_in` vs `opt_out` で利用率（Johnson & Goldstein 効果）と反対リアクタンスのトレードオフが再現するか。
   - 同一の絶対利得の施策で、`sunkCostThreat` / `inequityTrigger` / `delayedBenefit` の有無が想定通りの層（古参層・取り残され層）のズレを生むか。
3. **実験 3（CoBRA 閉ループ校正シミュレーション）:**
   - 3 タイプの模擬 LLM（①RLHF 過剰合理モデル、②過剰バイアスモデル、③人間近傍モデル）に対して CoBRA 5 課題バッテリーと閉ループ制御を回し、モデル間のバイアス分散（CBI 誤差）がどれだけ縮小するかを検証する。
