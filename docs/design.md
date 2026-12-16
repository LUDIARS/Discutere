# Architecture

[Overview](../README.md) · [日本語](design.ja.md)

The Node.js CLI can import and list records independently. When configured, the C++20 server in `native/` receives Discord events over a persistent Gateway connection. Discord commands do not require a public interactions endpoint. The HTTP server also provides [health and administration views](api.md).

The discussion model connects mechanics, observations, hypotheses and conclusions. A workspace can collect knowledge from several guilds. Check which guilds share a workspace before importing data.

| Directory | Responsibility |
| --- | --- |
| `native/src/discord_hook/` | Discord commands, permissions and routing |
| `native/src/core/` | Game knowledge and discussion actions |
| `native/src/api/` | HTTP handlers |
| `scripts/` and `native/sidecar/` | Node.js tools, document extraction and archive support |

See [setup](setup.md) for the two build paths and [recovery](spec-fragments.md#restore-a-backup) for data handling.
