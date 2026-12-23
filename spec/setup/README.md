# Discutere セットアップガイド (用途別)

「○○するための設定」を用途別にまとめたインデックス。各ガイドは独立して読める。
設定の全体像 (config ファイル / env / 優先順 / 全キー表) は
[`config-reference.md`](config-reference.md) を参照。

| やりたいこと | ガイド |
|---|---|
| AI に自走議論させたい (LLM backend) | [llm.md](llm.md) |
| 学習データを S3 にバックアップしたい | [backup.md](backup.md) |
| 全設定キーを確認したい | [config-reference.md](config-reference.md) |

## 最短起動

サーバーのビルドと起動は [`../../docs/setup.ja.md`](../../docs/setup.ja.md)、LLM の設定は [llm.md](llm.md)。
起動後にブラウザで `/flow` を開き、議題を入力する。

## 設定の優先順位

すべての設定は `default < discutere.config.json < env` の順で解決される
(`DISCUTERE_CONFIG` で config パス変更可)。秘密情報 (apiKey / AWS 鍵) は
config に直書きせず env 上書きを推奨。詳細は [config-reference.md](config-reference.md)。

## 関連設計ドキュメント

- 認証モデルの設計判断: [`../../CLAUDE.md`](../../CLAUDE.md)
- S3 バックアップの設計: [`../backup/DESIGN.md`](../backup/DESIGN.md)
- persona-engine: [`../persona-engine/DESIGN.md`](../persona-engine/DESIGN.md)
