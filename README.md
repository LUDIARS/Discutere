# Discutere

[![CI](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml)

A Discord discussion bot that compares an intended game experience with what players report.

[日本語](README.ja.md) · [Features](docs/features.md) · [Design and directories](docs/design.md) · [Setup](docs/setup.md) · [Provisional specifications](docs/spec-fragments.md)

## Role

Discutere separates design intent, player observations and possible explanations for a mismatch. Participants can use that gap to propose a testable change to the game.

## Start here

Follow [Setup](docs/setup.md) to build and test the C++20 service. The bot connects through the Discord Gateway. Node.js supports tools and sidecars.

For configuration, see the [configuration reference](spec/setup/config-reference.md). For deployment and recovery requirements, see [Provisional specifications](docs/spec-fragments.md).

## Commands and recovery

See the [CLI commands](docs/setup.md#cli-commands) for the demo, imports, exports and administration. The [Discord command table](README.ja.md#discord-コマンド) lists common commands and their permissions.

[Configure backups](spec/setup/backup.md) · [Restore a backup](spec/feature/backup/DESIGN.md#復元-リストア) · [Multiple guilds](spec/setup/multi-server.md)

[MIT license](LICENSE)
