# Optional Discord integration

[Overview](../README.md) · [日本語](discord.ja.md)

[Local CLI tools](commands.md) work without Discord. For chat, invite the bot to a test guild with application commands enabled. Set `discord.guildIds` to the intended guilds and inject `DISCUTERE_DISCORD_BOT_TOKEN` through the managed secret store. The Gateway uses an outbound connection. No public interactions endpoint is required.

The native server skips the Gateway without a token in development. Its current `production` startup guard rejects a missing token. For manual registration, configure `discord.applicationId` as well and run `npm run discord:register` only after checking the target guilds. Guilds can share knowledge in a workspace.

## Discussion and analysis

Replace angle brackets with your input. Discussion requests depend on `discord.requesterIds` and `discord.adminIds`. An empty pair grants no request access.

| Command | Purpose |
| --- | --- |
| `/mechanics-check spec:<text>` | Check design consistency. |
| `/level-check level:<text>` | Review layout and skill requirements. |
| `/debate topic:<text>` | Start a debate. |
| `/propose statement:<text>` | Propose a hypothesis. |
| `/validate mode:theory` | Validate by logic. Use `emotion` for player reactions. |
| `/integrate` | Integrate a validated hypothesis. |
| `/reject` | Reject a hypothesis. |
| `/discutere-queue` | Show the discussion queue. |
| `/discutere-discussions` | List discussions. Filter with `state` set to `draft`, `live` or `concluded`. |
| `/discutere-conclusions` | List conclusions. Add `gap:<id>` to inspect evidence. |
| `/discutere-paper-gap type:spec` | Report missing specifications in a paper. |
| `/economy-graph game:<title>` | Analyze the game economy. |

## Administrators

Only listed `discord.adminIds` can run these commands. An empty list disables them.

| Command | Purpose |
| --- | --- |
| `/discutere-status` | Inspect engine status. |
| `/discutere-kill enabled:false` | Pause automatic rules. Use `true` to resume. |
| `/discutere-backup` | Start a configured S3 backup. |
| `/persona-generate` | Generate or update personas from collected observations. |
