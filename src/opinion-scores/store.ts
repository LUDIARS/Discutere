/**
 * 議論の意見につけた点 (opinion_scores) の読み取り。
 * テーブルは KG (core.client.raw / better-sqlite3) に同居する。加点は C++ サーバの合意採点が行う。
 */

import type DatabaseType from "better-sqlite3";

type RawDb = DatabaseType.Database;

export function ensureOpinionScoreTable(db: RawDb): void {
  db.exec(
    `CREATE TABLE IF NOT EXISTS opinion_scores (
       target_id TEXT PRIMARY KEY,
       target_kind TEXT NOT NULL,
       score INTEGER NOT NULL DEFAULT 0,
       updated_at INTEGER NOT NULL
     );`
  );
}

export function getOpinionScore(db: RawDb, targetId: string): number {
  const row = db.prepare("SELECT score FROM opinion_scores WHERE target_id = ?").get(targetId) as
    | { score: number }
    | undefined;
  return row?.score ?? 0;
}
