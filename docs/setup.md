# Set up Discutere

[Overview](../README.md) · [日本語](../README.ja.md)

## Build and test the C++20 server

Start at the repository root with Git, CMake 3.24 or later, Ninja, C and C++20 compilers and OpenSSL 3 development files. The native build requires access to the private Lorica submodule. The first build needs network access to fetch dependencies. See the [native build guide](../native/README.md) for local dependency overrides.

```sh
git submodule update --init --recursive lib/lorica lib/lapilli lib/canalis
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build -j2
ctest --test-dir native/build --output-on-failure
```

The expected executable is `native/build/bin/discutere-server`, the path in the [service catalog](../excubitor.catalog.yaml). CTest runs the native tests. It does not verify a live Discord session.

## Prepare the tools and sidecars

Use the Node.js version in [.nvmrc](../.nvmrc). The tooling checks do not require Lorica. Follow the [CI workflow](../.github/workflows/ci.yml) from the repository root.

```sh
git submodule update --init --recursive --depth 1 lib/lapilli lib/canalis lib/vestigium lib/fundamentum
npm run setup:submodules -- --skip-git-update
npm ci
npm run check:sentiment-assets
npm run typecheck
npm run build
```

These commands prepare and check TypeScript dependencies and tools. CI also runs selected Node tests and shared harness checks. Check the native build separately with CTest. The [sidecars](../native/sidecar/README.md) use Node for document extraction and archive creation.

## CLI commands

Run these from the repository root after setup. Replace `<id>` with an existing record ID. Use a disposable workspace for commands that write data.

| Command | Purpose |
| --- | --- |
| `npm run test:setup-links` | Check dependency linking during setup. |
| `npm run test:vault-env` | Test how tools resolve local configuration. |
| `npm run test:core` | Run the TypeScript core tests. |
| `npm run persona-demo` | Run the mock discussion demo. The optional `-- --real-llm` flag requires a configured provider and sends requests externally. |
| `npm run crawl -- import data/games/sample-hollow-knight.md` | Import the bundled example. |
| `npm run crawl -- list` | List imported knowledge. |
| `npm run visualize -- hypothesis <id>` or `npm run visualize -- gap <id>` | Export the selected record as Markdown. |

The following commands affect configured services. Check the destination before running them.

| Command | Purpose |
| --- | --- |
| `npm run discord:register` | Register Discord commands for the configured application. |
| `npm run histrio:register-templates` | Register Histrio templates. |
| `npm run backup` | Run a [configured backup](../spec/setup/backup.md). See the [restore procedure](../spec/feature/backup/DESIGN.md#復元-リストア) before recovering data. |

## Connect a test guild

Use a disposable checkout and a separate Discord guild. Copy [the example configuration](../discutere.config.example.json) to `discutere.config.json`. Follow the [Discord guide](../spec/setup/discord.md) for permissions and command registration and the [LLM guide](../spec/setup/llm.md) for provider settings. Keep external collection disabled. Use the example file for non-secret settings only. Environment variables override JSON settings, which override defaults. In a managed deployment, Excubitor injects secrets from Vault at startup. Discutere does not load a local `.env` file. See the [configuration reference](../spec/setup/config-reference.md).

Skip the legacy `npm start` instruction in the Discord guide. For a local test with the required environment already injected, run `./native/build/bin/discutere-server` from the repository root. The [package scripts](../package.json) define no `start` command.
