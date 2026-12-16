# Set up Discutere

[Overview](../README.md) · [日本語](setup.ja.md)

## Local CLI

Start in the root of a fresh checkout with Git, Node.js 24.14.1 (from `.nvmrc`) and npm. Use a disposable workspace because the import writes to the local database. No Discord configuration, running server or private Lorica checkout is needed for these steps.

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

If tsx cannot open its IPC pipe, see the [Node.js invocation](commands.md).

Look for Hollow Knight, three mechanics and two aesthetics. The demo uses a mock model. A completed run may produce no hypotheses. See [CLI commands](commands.md) for tests and exports.

## Native server

For the C++20 server, add a C compiler, a C++20 compiler, CMake 3.24 or later, Ninja, OpenSSL 3 development files and access to private Lorica. The first build fetches dependencies.

```sh
git submodule update --init --recursive lib/lorica lib/lapilli lib/canalis
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build -j2
ctest --test-dir native/build --output-on-failure
```

For local development, run `./native/build/bin/discutere-server` from the repository root and check [service health](api.md). Without a bot token the development server skips the Gateway. The current production startup guard requires a token. See [Discord integration](discord.md) before deployment. CTest covers the native build separately from the Node.js CI checks.

## Configuration

Use `discutere.config.example.json` as a template for non-secret settings in `discutere.config.json`. Environment variables override the file, which overrides defaults. Excubitor injects managed secrets from Vault. Keep external collection disabled during local trials.
