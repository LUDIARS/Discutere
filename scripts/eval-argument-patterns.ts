import { readFileSync } from "node:fs";
import { parseArgs } from "node:util";
import { getConfig } from "../src/config.js";
import { evaluateArgumentPatterns, type PatternCatalog } from "../src/flow/argument-pattern-eval/discrimination.js";
import { measureNextChecks } from "../src/flow/argument-pattern-eval/metrics.js";
import { readPatternEvaluation } from "../src/flow/argument-pattern-eval/read-session.js";
import { buildFlowEvalLlm } from "./flow-eval-llm.js";

const { values } = parseArgs({ options: {
  db: { type: "string" },
  session: { type: "string" },
  baseline: { type: "string" },
  "max-texts": { type: "string", default: "12" },
} });
const maxTexts = Number(values["max-texts"]);
if (!values.db || !values.session || !Number.isSafeInteger(maxTexts) || maxTexts < 1) {
  throw new Error("使い方: npm run eval:argument-patterns -- --db <flow.db> --session <id> [--baseline <id>] [--max-texts <正の整数>]");
}

const session = readPatternEvaluation(values.db, values.session, values.baseline);
const catalog: PatternCatalog = JSON.parse(readFileSync(new URL("../data/argument-patterns.json", import.meta.url), "utf8"));
const config = getConfig();
const scores = await evaluateArgumentPatterns(session.utterances, catalog, maxTexts,
  buildFlowEvalLlm(), config.flow.dialectic.judgeModel || undefined);
const withPatterns = measureNextChecks(session.summary);
const withoutPatterns = session.baselineSummary === undefined ? null : measureNextChecks(session.baselineSummary);

console.log(JSON.stringify({
  session: values.session,
  baseline: values.baseline ?? null,
  referenceCatalog: catalog.version,
  eligibleUtterances: session.utterances.length,
  chanceAccuracy: 0.5,
  ...scores,
  nextChecks: {
    withPatterns,
    withoutPatterns,
    delta: withPatterns && withoutPatterns ? {
      count: withPatterns.count - withoutPatterns.count,
      diversity: withPatterns.diversity - withoutPatterns.diversity,
    } : null,
  },
}, null, 2));
