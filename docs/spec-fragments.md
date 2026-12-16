# Discutere provisional specification fragments

[Overview](../README.md) · [日本語](../README.ja.md)

Each fragment records a validation requirement or deployment decision. Do not infer that untested behavior is missing just because it is listed here.

| Fragment | Source | Acceptance evidence |
| --- | --- | --- |
| Native / Node parity | [native/README.md](../native/README.md) | Compare supported commands and explicitly document Node-only tooling. |
| Crawler approval and provenance | [spec/feature/crawler/DESIGN.md](../spec/feature/crawler/DESIGN.md) | Verify licensing, source references and reproducibility on a small synthetic import. |
| Backup recovery | [Backup setup](../spec/setup/backup.md) · [Restore procedure](../spec/feature/backup/DESIGN.md#復元-リストア) | Restore a synthetic discussion in an empty checkout and compare the recovered files with the originals. |
