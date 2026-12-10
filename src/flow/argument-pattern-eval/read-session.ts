import Database from "better-sqlite3";
import { blindUtterance, type PatternUtterance } from "./discrimination.js";

interface SessionConclusion {
  summary: string;
  theme: string;
  flow: string;
  tags: string;
  engineVersion: string | null;
  patterned: number;
}

export function readPatternEvaluation(dbFile: string, sessionId: string, baselineId?: string) {
  const db = new Database(dbFile, { readonly: true, fileMustExist: true });
  try {
    return db.transaction(() => {
      const findConclusion = db.prepare<[string], SessionConclusion>(
        "SELECT c.summary, p.theme, p.flow, p.tags_json AS tags, c.engine_version AS engineVersion, " +
        "EXISTS (SELECT 1 FROM flow_session_persona s WHERE s.session_id = c.session_id " +
        "AND (s.script_pattern IS NOT NULL OR s.reasoning_style IS NOT NULL)) AS patterned " +
        "FROM flow_conclusion c JOIN discussion_paper p ON p.id = c.paper_id WHERE c.session_id = ? AND c.concluded = 1",
      );
      const session = findConclusion.get(sessionId);
      if (!session?.patterned) throw new Error("対象は論述パターン付きで完了した議論を指定してください");
      const baseline = baselineId ? findConclusion.get(baselineId) : undefined;
      if (baselineId && (!baseline || baseline.patterned || baseline.theme !== session.theme ||
          baseline.flow !== session.flow || baseline.tags !== session.tags || baseline.engineVersion !== session.engineVersion)) {
        throw new Error("比較対象には同じ議題・議論種別・タグ・エンジン版で完了したパターンなしの議論を指定してください");
      }

      const names = db.prepare<[string], { persona_name: string }>(
        "SELECT DISTINCT persona_name FROM flow_utterance WHERE session_id = ?",
      ).all(sessionId).map(({ persona_name }) => persona_name);
      const rows = db.prepare<[string], Omit<PatternUtterance, "opening"> & { opening: number }>(
        "SELECT u.text, (u.act = 'claim') AS opening, s.script_pattern AS scriptId, s.reasoning_style AS styleId " +
        "FROM flow_utterance u JOIN flow_session_persona s ON s.session_id = u.session_id AND s.id = u.persona_id " +
        "WHERE u.session_id = ? AND u.role != 'facilitator' AND u.is_error = 0 " +
        "AND u.act IN ('claim', 'rebut', 'concede', 'question') " +
        "AND (s.script_pattern IS NOT NULL OR s.reasoning_style IS NOT NULL) ORDER BY u.round, u.turn, u.id",
      ).all(sessionId);
      return {
        summary: session.summary,
        baselineSummary: baseline?.summary,
        utterances: rows.map((row) => ({ ...row, opening: row.opening === 1, text: blindUtterance(row.text, names) })),
      };
    })();
  } finally {
    db.close();
  }
}
