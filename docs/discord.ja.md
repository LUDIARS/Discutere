# 任意の Discord 連携

[概要](../README.ja.md) · [English](discord.md)

[ローカルの CLI](commands.ja.md) は Discord なしで使える。チャットを使う場合は、アプリケーションコマンドを有効にして、検証用サーバーに Bot を招待する。`discord.guildIds` に対象サーバーを指定し、`DISCUTERE_DISCORD_BOT_TOKEN` をシークレット管理ツールから環境変数として渡す。Gateway は外向きに接続するため、受信用 URL の公開は不要だ。

開発時はトークンが空なら Gateway 接続を省略する。`production` ではトークンが未設定だとサーバーの起動に失敗する。手動登録には `discord.applicationId` も設定し、対象サーバーを確認してから `npm run discord:register` を実行する。複数のサーバーで同じワークスペースの知識を共有できる。

## 議論と分析

山括弧の部分を入力内容に置き換える。議論の依頼には `discord.requesterIds` と `discord.adminIds` の設定が適用される。両方とも空なら依頼はすべて拒否される。

| 操作 | 用途 |
| --- | --- |
| `/mechanics-check spec:<text>` | ゲームメカニクスの整合性をチェックする。 |
| `/level-check level:<text>` | ステージの配置や必要なスキルをチェックする。 |
| `/debate topic:<text>` | 議題を指定して討論を始める。 |
| `/propose statement:<text>` | 仮説を提案する。 |
| `/validate mode:theory` | 仮説の論理的な整合性を検証する。プレイヤーの感情を基準にする場合は `emotion` を指定する。 |
| `/integrate` | 検証済みの仮説を採用する。 |
| `/reject` | 仮説を棄却する。 |
| `/discutere-queue` | 議論キューを確認する。 |
| `/discutere-discussions` | 議論を一覧表示する。`state` に `draft`、`live`、`concluded` を指定して絞り込める。 |
| `/discutere-conclusions` | 結論を一覧表示する。`gap:<id>` の指定で根拠を表示する。 |
| `/discutere-paper-gap type:spec` | 議論資料で不足している仕様を報告する。 |
| `/economy-graph game:<title>` | ゲーム内経済を分析する。 |

## 管理者専用

`discord.adminIds` に登録された利用者だけが実行できる。空の場合は無効だ。

| 操作 | 用途 |
| --- | --- |
| `/discutere-status` | エンジンの状態を確認する。 |
| `/discutere-kill enabled:false` | 自動実行ルールを停止する。再開には `true` を指定する。 |
| `/discutere-backup` | 設定済みの S3 にバックアップする。 |
| `/persona-generate` | 収集済みのプレイヤーフィードバックからペルソナを生成・更新する。 |
