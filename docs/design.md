# Discutere design and directory guide

[Overview](../README.md) · [日本語](../README.ja.md)

The discussion model separates learning, emotion and synthesis. Synthesis uses differences between design intent and reported experience to suggest hypotheses for testing.

The bot maintains a WebSocket connection to the Discord Gateway. A public interactions endpoint is unnecessary. Keep external collection disabled during local development.

| Directory | Responsibility | Reference |
| --- | --- | --- |
| `native/` | Canonical C++ service and build | [native/CMakeLists.txt](../native/CMakeLists.txt) |
| `scripts/` | Node supporting tools and dependency setup | [scripts/setup-submodules.mjs](../scripts/setup-submodules.mjs) |
| `docs/` | Discussion design | [docs/discatier_implementation_plan.md](../docs/discatier_implementation_plan.md) |
| `spec/setup/` | Optional integration setup | [spec/setup/discord.md](../spec/setup/discord.md) |
