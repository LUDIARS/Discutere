# 任意の Discord 連携

[概要](../README.ja.md) · [English](discord.md)

[ローカルの CLI](commands.ja.md) は Discord なしで使えます。チャットを使う場合は、検証用サーバーにアプリコマンドを有効にして Bot を招待します。`discord.guildIds` に対象サーバーを指定し、`DISCUTERE_DISCORD_BOT_TOKEN` を秘密情報の管理基盤から注入します。Gateway は外向きに接続するため、受信用 URL の公開は不要です。

開発時はトークンが空なら Gateway 接続を省略します。現行の常駐サーバーは `production` でトークンがない場合、起動時の検査で停止します。手動登録には `discord.applicationId` も設定し、対象サーバーを確認してから `npm run discord:register` を実行します。複数のサーバーで同じワークスペースの知識を共有できます。

## 議論と分析

山括弧の部分を入力内容に置き換えてください。議論の依頼には `discord.requesterIds` と `discord.adminIds` の設定が適用されます。両方とも空なら依頼はすべて拒否されます。

| 操作 | 用途 |
| --- | --- |
| `/mechanics-check spec:<text>` | ゲームの仕組みの整合性を診断します。 |
| `/level-check level:<text>` | ステージの配置や必要な技能を診断します。 |
| `/debate topic:<text>` | 議題を指定して討論を始めます。 |
| `/propose statement:<text>` | 仮説を提案します。 |
| `/validate mode:theory` | 論理で検証します。感情での検証には `emotion` を指定します。 |
| `/integrate` | 検証済みの仮説を採用します。 |
| `/reject` | 仮説を棄却します。 |
| `/discutere-queue` | 議論キューを確認します。 |
| `/discutere-discussions` | 議論を一覧します。`state` に `draft`、`live`、`concluded` を指定して絞り込めます。 |
| `/discutere-conclusions` | 結論を一覧します。`gap:<id>` の指定で根拠を表示します。 |
| `/discutere-paper-gap type:spec` | 議論資料で不足している仕様を報告します。 |
| `/economy-graph game:<title>` | ゲーム内経済を分析します。 |

## 管理者専用

`discord.adminIds` に登録された利用者だけが実行できます。空の場合は無効です。

| 操作 | 用途 |
| --- | --- |
| `/discutere-status` | エンジンの状態を確認します。 |
| `/discutere-kill enabled:false` | 自走ルールを停止します。再開には `true` を指定します。 |
| `/discutere-backup` | 設定済みの S3 にバックアップします。 |
| `/persona-generate` | 収集済みの声からペルソナを生成・更新します。 |
