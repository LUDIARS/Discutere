# CLI コマンド一覧

[概要](../README.ja.md) · [English](commands.md)

[セットアップ](setup.ja.md)後にリポジトリのルートから実行します。書き出し時は `<id>` を実在するレコード ID に置き換えます。取り込みやデモにはテストデータを使ってください。

| 操作 | 用途 |
| --- | --- |
| `npm run crawl -- import data/games/sample-hollow-knight.md` | 使用中の知識グラフにサンプルを取り込みます。 |
| `npm run crawl -- list` | ゲーム、仕組み、体験の要素を一覧します。 |
| `npm run visualize -- hypothesis <id>` | 仮説を Markdown で書き出します。 |
| `npm run visualize -- gap <id>` | 設計上の課題を Markdown で書き出します。 |
| `npm run persona-demo` | モックデモを実行します。`-- --real-llm` を加えると設定先のモデルにリクエストを送信します。 |
| `npm run test:setup-links` | 依存パッケージのリンクを検査します。 |
| `npm run test:vault-env` | 環境変数の取り扱いを検査します。 |
| `npm run test:core` | TypeScript 版コアをテストします。 |
| `npm run test:backup` | ローカルでのアーカイブ作成をテストします。 |

tsx の CLI がプロセス間通信用のパイプを開けない場合は、依存関係の導入後に同じスクリプトを Node.js から実行できます。取り込みには新しい作業領域を使います。

```sh
node --import tsx scripts/crawl.ts import data/games/sample-hollow-knight.md
node --import tsx scripts/crawl.ts list
node --import tsx scripts/persona-engine-demo.ts
```

## 外部サービス

実行前に接続先を確認してください。

| 操作 | 用途 |
| --- | --- |
| `npm run histrio:register-templates` | Histrio のテンプレートを登録します。 |
| `npm run backup` | 設定済みの S3 バケットにバックアップします。 |

[バックアップの復元](spec-fragments.ja.md#バックアップの復元) · [任意の Discord 連携とコマンド](discord.ja.md)
