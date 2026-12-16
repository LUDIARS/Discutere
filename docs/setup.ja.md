# セットアップ

[概要](../README.ja.md) · [English](setup.md)

## ローカルの CLI

Git、Node.js 24.14.1（`.nvmrc` の指定）、npm を用意する。インポート時にデータベースに書き込むため、新しい検証用コピーのルートで実行する。Discord の設定、サーバーの起動、Lorica は不要だ。

```sh
git submodule update --init --recursive --depth 1 lib/lapilli lib/canalis lib/vestigium lib/fundamentum
npm run setup:submodules -- --skip-git-update
npm ci
npm run check:sentiment-assets
npm run typecheck
npm run build
```

```sh
npm run crawl -- import data/games/sample-hollow-knight.md
npm run crawl -- list
npm run persona-demo
```

tsx が IPC パイプを開けない場合は [Node.js からの実行方法](commands.ja.md)を参照する。

Hollow Knight のメカニクスが3件、プレイヤー体験の要素が2件表示されることを確認する。デモはモックを使用するため、正常終了しても仮説が生成されない場合がある。テストやエクスポートは [CLI コマンド一覧](commands.ja.md)を参照する。

## 常駐サーバー

C コンパイラー、C++20 対応コンパイラー、CMake 3.24 以上、Ninja、OpenSSL 3 の開発ファイル、Lorica へのアクセス権を追加で用意する。初回ビルドでは依存関係を取得する。

```sh
git submodule update --init --recursive lib/lorica lib/lapilli lib/canalis
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build -j2
ctest --test-dir native/build --output-on-failure
```

ローカル開発ではリポジトリのルートから `./native/build/bin/discutere-server` を起動し、[稼働状態](api.ja.md)を確認する。開発時に Bot トークンがなければ Gateway 接続を省略する。本番環境では起動時に Bot トークンが必要だ。デプロイ前に [Discord 連携](discord.ja.md)を確認する。ネイティブ版は Node.js 向けの CI とは別に CTest でチェックする。

## 設定

`discutere.config.example.json` を参考に、機密情報を含まない設定値を `discutere.config.json` に記入する。環境変数、設定ファイル、既定値の順に優先される。運用時は Excubitor が Vault からシークレットを読み込んで環境変数に設定する。ローカルテストでは外部データの収集を無効にする。
