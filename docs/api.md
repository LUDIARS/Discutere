# HTTP API

[Overview](../README.md) · [日本語](api.ja.md)

The following read-only routes belong to the [native server](setup.md). Use the configured service origin. Keep administrative routes on a trusted network and use the deployment’s authorized administrator access.

| Request | Successful response |
| --- | --- |
| `GET /health` | JSON `{"status":"ok","service":"discutere"}`. This checks the HTTP process only. |
| `GET /api/admin/status` | JSON including `persona_engine_attached`, `rules_runtime_enabled`, `persona_count` and `rule_count`. |
| `GET /api/admin/queue` | JSON with `activeSessions`, `openGaps`, `pendingHypotheses` and `totals` for the workspace. |
| `GET /api/admin/dashboard` | The administration page in HTML. |

The three admin routes require the admin role. An empty user ID yields 401 and insufficient privileges yield 403. A healthy HTTP response does not confirm that the persona engine is attached. Check `persona_engine_attached` before interpreting the counts.
