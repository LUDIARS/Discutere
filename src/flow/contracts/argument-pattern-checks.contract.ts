import type { NextCheckMetrics } from "../argument-pattern-eval/metrics.js";

export default {
  post(result: NextCheckMetrics | null, conclusion: string): true | string {
    const sections = conclusion.split(/^# 次に確かめること\r?$/m);
    const section = sections.length > 1 ? sections.at(-1)?.split(/^# /m)[0] : undefined;
    if (section === undefined) return result === null ? true : "欄が無い結論を集計した";
    const tags = [...section.matchAll(/^- \[(事実|遊び手の体験|実装|リスク)\] \S/gm)].map((entry) => entry[1]);
    return result && result.count === tags.length && result.diversity === new Set(tags).size
      ? true : "確認項目の件数または分類の種類数が結論と一致しない";
  },
};
