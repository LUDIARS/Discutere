# Discutere

[English](README.md) · [![CI](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml)

Discutere はゲーム設計の議論を支援するツールです。設計者が狙った体験とプレイヤーの感想を比べ、ずれが生じた理由を検証可能な仮説にまとめます。

## 機能一覧

ローカルの資料は CLI で操作できます。議論や管理の機能は、選んだ連携先と権限に応じて利用できます。

| 目的 | できること |
| --- | --- |
| 設計を点検する | ルールの矛盾や、ステージの配置からプレイヤーが技能を学べるかを調べます。 |
| 議論を進める | 議題を指定して討論を始め、進行中の議論や未解決の課題を確認します。 |
| 仮説を検証する | ずれの理由を提案し、論理やプレイヤーの感情に照らして検証した後、採用または棄却します。 |
| 判断の根拠をたどる | 結論を一覧し、特定の課題について結論に至った議論を読み返します。 |
| ゲームの知識を整理する | Markdown を取り込み、ゲームの仕組みを一覧し、仮説や課題の根拠を書き出します。 |
| サービスを運用する | キューとエンジンの状態を確認し、自走ルールの停止や、設定済みの S3 へのバックアップを行います。 |

[機能ガイド](docs/features.ja.md) · [CLI コマンド](docs/commands.ja.md) · [HTTP API](docs/api.ja.md)

## セットアップ

[Node.js の CLI でサンプルを試す](docs/setup.ja.md)ところから始められます。資料の取り込みやモックデモには、サーバーの起動、Discord アカウント、モデルの認証情報は不要です。チャット操作と常駐サーバーの本番起動条件は[Discord 連携](docs/discord.ja.md)を参照してください。

[設計と構成](docs/design.ja.md) · [検証と復旧](docs/spec-fragments.ja.md) · [バックアップの復元](docs/spec-fragments.ja.md#バックアップの復元)

ライセンスは MIT です。
