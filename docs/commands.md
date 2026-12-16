# Optional tools and CLI commands

[Overview](../README.md) · [日本語](commands.ja.md)

## Optional tool setup

The repository CLI and the document and archive sidecars use Node.js. For these features, install Git, the Node.js version in `.nvmrc` and npm. Run the following from the repository root.

```sh
git submodule update --init --recursive --depth 1 lib/lapilli lib/canalis lib/vestigium lib/fundamentum
npm run setup:submodules -- --skip-git-update
npm ci
npm run check:sentiment-assets
npm run typecheck
npm run build
```

## CLI

Run these commands from the repository root. See [server setup](setup.md) for the native build. Replace `<id>` with a record ID before running an export. Use test data for imports and demos.

| Command | Purpose |
| --- | --- |
| `npm run crawl -- import data/games/sample-hollow-knight.md` | Import the example into the active knowledge graph. |
| `npm run crawl -- list` | List games, mechanics and aesthetics. |
| `npm run visualize -- hypothesis <id>` | Export a hypothesis to Markdown. |
| `npm run visualize -- gap <id>` | Export a design gap to Markdown. |
| `npm run persona-demo` | Run the mock demo. Adding `-- --real-llm` sends requests to a configured model. |
| `npm run test:setup-links` | Check dependency links. |
| `npm run test:vault-env` | Test environment variable handling. |
| `npm run test:core` | Run the TypeScript core tests. |
| `npm run test:backup` | Test local archive creation. |

If the tsx CLI cannot open its IPC pipe, Node can load the same local entry points after installation. Use a fresh workspace for the import.

```sh
node --import tsx scripts/crawl.ts import data/games/sample-hollow-knight.md
node --import tsx scripts/crawl.ts list
node --import tsx scripts/persona-engine-demo.ts
```

## External services

Confirm the destination before running these commands.

| Command | Purpose |
| --- | --- |
| `npm run histrio:register-templates` | Register Histrio templates. |
| `npm run backup` | Back up data to the configured S3 bucket. |

[Backup recovery](spec-fragments.md#restore-a-backup) · [Optional Discord commands](discord.md)
