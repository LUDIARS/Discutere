# Verification and recovery

[Overview](../README.md) · [日本語](spec-fragments.ja.md)

## Before deployment

- Compare the output of the [local CLI](commands.md) with the intended [server](setup.md) workflow using disposable data. The Node.js tests do not establish native parity.
- Check source permissions and provenance before importing third-party material. Keep external collection disabled in local tests.
- Verify the target bucket, prefix and workspace before uploading a backup. Archive tests exercise local files only.

## Restore a backup

Retrieve the trusted `.tar.gz` for the required workspace and date from S3. Allow for retrieval delays on archival storage. Inspect the file list and extract into an empty staging directory. Check the active knowledge graph and the persona and discussion databases against the original inventory. Missing targets can be skipped during archive creation. Verify the copy in isolation before replacing any live data.

The repository’s Japanese restore notes are in `spec/feature/backup/DESIGN.md`.
