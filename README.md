# Discutere

[日本語](README.ja.md) · [![CI](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml)

Discutere helps game design teams compare the experience they intended with what players report, then turn the difference into a hypothesis they can test.

## Features

The CLI handles local data. Discussion and administration features depend on the selected integration and permissions.

| Task | What you can do |
| --- | --- |
| Review a design | Check mechanics for inconsistencies and examine how a level teaches a skill. |
| Run a discussion | Start a debate on a topic and follow active discussions and unresolved questions. |
| Evaluate hypotheses | Propose an explanation, check it against logic or player reactions, then integrate or reject it. |
| Revisit decisions | Browse conclusions and inspect the discussion behind a specific design gap. |
| Work with game knowledge | Import Markdown, list game mechanics and export evidence for a hypothesis or gap. |
| Operate the service | Inspect the queue and engine status, pause automatic rules and back up learning data to a configured S3 bucket. |

[Feature guide](docs/features.md) · [CLI commands](docs/commands.md) · [HTTP API](docs/api.md)

## Setup

[Try the bundled example with the Node.js CLI](docs/setup.md). You can import game notes and run a mock demo without a server, Discord account or model credentials. The [Discord integration](docs/discord.md) covers chat commands and the native server’s production requirements.

[Architecture](docs/design.md) · [Verification and recovery](docs/spec-fragments.md) · [Restore a backup](docs/spec-fragments.md#restore-a-backup)

License: MIT.
