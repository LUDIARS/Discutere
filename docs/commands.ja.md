# CLI コマンド一覧

[概要](../README.ja.md) · [English](commands.md)

[セットアップ](setup.ja.md)後にリポジトリのルートから実行する。エクスポート時は `<id>` を実在するレコード ID に置き換える。インポートやデモにはテストデータを使う。

| 操作 | 用途 |
| --- | --- |
| `npm run crawl -- import data/games/sample-hollow-knight.md` | 使用中の知識グラフにサンプルをインポートする。 |
| `npm run crawl -- list` | ゲーム、メカニクス、プレイヤー体験の要素を一覧表示する。 |
| `npm run visualize -- hypothesis <id>` | 仮説を Markdown 形式でエクスポートする。 |
| `npm run visualize -- gap <id>` | 設計上の課題を Markdown 形式でエクスポートする。 |
| `npm run persona-demo` | モックデモを実行する。`-- --real-llm` を加えると設定先のモデルにリクエストを送信する。 |
| `npm run test:setup-links` | 依存パッケージのリンクをチェックする。 |
| `npm run test:vault-env` | 環境変数の取り扱いをチェックする。 |
| `npm run test:core` | TypeScript 版コアをテストする。 |
| `npm run test:backup` | ローカルでのアーカイブ作成をテストする。 |

tsx の CLI が IPC パイプを開けない場合は、依存関係の導入後に同じスクリプトを Node.js から実行できる。インポートには新しいワークスペースを使う。

```sh
node --import tsx scripts/crawl.ts import data/games/sample-hollow-knight.md
node --import tsx scripts/crawl.ts list
node --import tsx scripts/persona-engine-demo.ts
```

## 外部サービス

実行前に接続先を確認する。

| 操作 | 用途 |
| --- | --- |
| `npm run histrio:register-templates` | Histrio のテンプレートを登録する。 |
| `npm run backup` | 設定済みの S3 バケットにバックアップする。 |

[バックアップの復元](spec-fragments.ja.md#バックアップの復元) · [任意の Discord 連携とコマンド](discord.ja.md)
