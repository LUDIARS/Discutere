# セットアップ

[概要](../README.ja.md) · [English](setup.md)

## ローカルの CLI

Git、Node.js 24.14.1（`.nvmrc` の指定）、npm を用意します。取り込みでデータベースに書き込むため、新しい検証用コピーのルートで実行してください。Discord の設定、サーバーの起動、非公開の Lorica は不要です。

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

tsx が通信パイプを開けない場合は [Node.js からの実行方法](commands.ja.md)を参照してください。

Hollow Knight のゲームの仕組みが3件、体験の要素が2件表示されることを確認します。デモはモックを使用するため、正常終了しても仮説が生成されない場合があります。テストや書き出しは [CLI コマンド一覧](commands.ja.md)を参照してください。

## 常駐サーバー

C コンパイラー、C++20 対応コンパイラー、CMake 3.24 以上、Ninja、OpenSSL 3 の開発ファイル、非公開の Lorica へのアクセス権を追加で用意します。初回ビルドでは依存関係を取得します。

```sh
git submodule update --init --recursive lib/lorica lib/lapilli lib/canalis
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build -j2
ctest --test-dir native/build --output-on-failure
```

ローカル開発ではリポジトリのルートから `./native/build/bin/discutere-server` を起動し、[稼働状態](api.ja.md)を確認します。開発時に Bot トークンがなければ Gateway 接続を省略します。現行の本番起動時にはトークンが必要です。配備前に [Discord 連携](discord.ja.md)を確認してください。ネイティブ版は Node.js 向けの CI とは別に CTest で検査します。

## 設定

`discutere.config.example.json` を参考に、秘密を含まない項目を `discutere.config.json` に記入します。環境変数、設定ファイル、既定値の順に優先されます。運用時は Excubitor が Vault から秘密情報を注入します。ローカルの試行中は外部収集を無効にしてください。
