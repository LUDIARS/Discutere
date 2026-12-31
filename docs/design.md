# Architecture

[Overview](../README.md) · [日本語](design.ja.md)

The [optional CLI](commands.md) can import and list records independently. The C++20 server in `native/` serves the discussion pages over HTTP, along with [health and administration views](api.md).

The discussion model connects mechanics, observations, hypotheses and conclusions. A workspace can collect knowledge from several guilds. Check which guilds share a workspace before importing data.

| Directory | Responsibility |
| --- | --- |
| `native/src/flow/` | Discussion flow and its web pages |
| `native/src/core/` | Game knowledge and discussion actions |
| `native/src/api/` | HTTP handlers |
| `native/sidecar/` | Helper executables: document extraction and worker callbacks |
| `scripts/` | CLI tools (Node.js) |

See [setup](setup.md) for releases and source builds and [recovery](spec-fragments.md#restore-a-backup) for data handling.
