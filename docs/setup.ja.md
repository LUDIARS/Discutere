# セットアップ

[概要](../README.ja.md) · [English](setup.md)

## GitHub Releases から導入

[リリース一覧](https://github.com/LUDIARS/Discutere/releases)から対象バージョンを選び、Assets に利用する OS と CPU に対応したバイナリがあるか確認する。配布パッケージがある場合はダウンロードし、リリースノートに従って展開・起動する。

v1.1.0 に添付バイナリはない。GitHub が自動生成する Source code には実行ファイルやサブモジュールの内容が含まれない。現行のサーバーを使う場合は以下の手順でリポジトリをクローンする。

## CMake でビルド

Git、CMake 3.24 以上、Ninja、C コンパイラー、C++20 対応コンパイラー、OpenSSL 3 の開発ファイルを用意する。初回の構成時に依存ライブラリをダウンロードする。既にクローン済みの場合はリポジトリのルートで3行目から実行する。

```sh
git clone https://github.com/LUDIARS/Discutere.git
cd Discutere
git submodule update --init --recursive lib/lorica lib/lapilli lib/canalis
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build -j2
ctest --test-dir native/build --output-on-failure
```

## 起動とヘルスチェック

ビルド後、リポジトリのルートから起動する。

```sh
./native/build/bin/discutere-server
```

別のターミナルから [HTTP API](api.ja.md) のヘルスチェックを実行する。以下はデフォルトの接続先。

```sh
curl -fsS http://127.0.0.1:3110/health
```

正常時は `{"status":"ok","service":"discutere"}` が返る。ローカル開発では Bot トークンがなければ Gateway 接続をスキップする。本番起動時はトークンが必須。[Discord 連携](discord.ja.md)を参照。

PDF・DOCX のテキスト抽出やバックアップのアーカイブ作成には別プロセスが必要。[補助ツールのセットアップ](commands.ja.md)を参照。

## 設定

`discutere.config.example.json` を参考に、機密情報を含まない設定値を `discutere.config.json` に記入する。環境変数、設定ファイル、既定値の順に優先される。運用時は Excubitor が Vault からシークレットを読み込んで環境変数に設定する。ローカルテストでは外部データの収集を無効にする。
