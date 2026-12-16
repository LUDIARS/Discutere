# Discutere

[日本語](README.ja.md) · [![CI](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/LUDIARS/Discutere/actions/workflows/ci.yml)

Discutere helps game design teams compare the experience they intended with what players report, then turn the difference into a hypothesis they can test.

## Features

Discussion and administration features depend on the selected integration and permissions.

| Task | What you can do |
| --- | --- |
| Review a design | Check mechanics for inconsistencies and examine how a level teaches a skill. |
| Discuss on Discord | Use a slash command to start a discussion on a topic in a channel. |
| Manage discussions | Check the queue for active discussions, open gaps and hypotheses awaiting validation. |
| Evaluate hypotheses | Propose an explanation, check it against logic or player reactions, then integrate or reject it. |
| Revisit decisions | Browse conclusions and inspect the discussion behind a specific design gap. |
| Work with game knowledge | Import Markdown, list game mechanics and export evidence for a hypothesis or gap. |
| Operate the service | Inspect the queue and engine status, pause automatic rules and back up learning data to a configured S3 bucket. |

[Feature guide](docs/features.md) · [Commands](docs/commands.md) · [HTTP API](docs/api.md)

## Setup

- **Install a release.** Check [GitHub Releases](https://github.com/LUDIARS/Discutere/releases) for a binary for your platform. If no executable is available, build from source.
- **Build from source.** Follow the [CMake instructions](docs/setup.md#build-with-cmake) to build and run the C++20 server locally.

Local development works without Discord. See [Discord integration](docs/discord.md) for production startup requirements.

[Architecture](docs/design.md) · [Verification and recovery](docs/spec-fragments.md) · [Restore a backup](docs/spec-fragments.md#restore-a-backup)

## Dependencies and integrations

| Repository | Type | Purpose |
| --- | --- | --- |
| [Lapilli](https://github.com/LUDIARS/Lapilli) | Submodule | Shared libraries for model calls and sentiment analysis |
| [Canalis](https://github.com/LUDIARS/Canalis) | Submodule | External content retrieval, including Notion pages |
| [Fundamentum](https://github.com/LUDIARS/Fundamentum) | Submodule | Discussion data export |
| [Vestigium](https://github.com/LUDIARS/Vestigium) | Submodule | Logging submodule checked out by CI |
| [Lorica](https://github.com/LUDIARS/Lorica) | Submodule | Build-time hardening for C++ |
| [AIFormat](https://github.com/LUDIARS/AIFormat) | CI | Shared CI checks |
| [Excubitor](https://github.com/LUDIARS/Excubitor) | Integration | Service startup and environment configuration |
| [Cernere](https://github.com/LUDIARS/Cernere) | Integration | Service-to-service authentication |
| [Histrio](https://github.com/LUDIARS/Histrio) | Integration | Persona template registration and lookup |
| [Volputas](https://github.com/LUDIARS/Volputas) | Integration | Player feedback retrieval through the Voluptas service |
| Ingenium | Integration | Incoming AI playtest feedback |
| [Concordia](https://github.com/LUDIARS/Concordia) | Integration | Delivery of improvement proposals based on discussion outcomes |

## License

MIT
