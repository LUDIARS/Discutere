import type { LLMClient } from "../../persona-engine/llm/client.js";
import { askDiscriminate } from "../proxy/eval/probes.js";
import { scorePatternGuesses, type PatternGuess } from "./metrics.js";

export interface PatternCatalog {
  version: string;
  scriptPatterns: { id: string; position: string; exchange: string; stress: string }[];
  reasoningStyles: { id: string; line: string }[];
}

export interface PatternUtterance {
  text: string;
  opening: boolean;
  scriptId: string | null;
  styleId: string | null;
}

export function blindUtterance(text: string, names: readonly string[]): string {
  const alternatives = [...new Set(names)].filter(Boolean).sort((a, b) => b.length - a.length)
    .map((name) => name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"));
  return alternatives.length ? text.replace(new RegExp(alternatives.join("|"), "gu"), "[発言者]") : text;
}

async function measureAxis(
  rows: readonly PatternUtterance[],
  candidates: readonly { id: string; describe: (row: PatternUtterance) => string }[],
  assignedId: (row: PatternUtterance) => string | null,
  maxTexts: number,
  llm: LLMClient,
  model?: string,
) {
  const guesses: PatternGuess[] = [];
  for (const row of rows) {
    if (guesses.length >= maxTexts) break;
    const correct = candidates.find((candidate) => candidate.id === assignedId(row));
    if (!correct || !row.text.trim()) continue;
    const others = candidates.filter((candidate) => candidate !== correct);
    if (!others.length) continue;
    const index = guesses.length;
    const wrong = others[Math.floor(index / 2) % others.length];
    const expected = index % 2 === 0 ? 1 : 2;
    const first = expected === 1 ? correct : wrong;
    const second = expected === 1 ? wrong : correct;
    const answer = await askDiscriminate(llm, [first.describe(row), second.describe(row)], row.text, model, "パターン");
    guesses.push({ expected, answer });
  }
  return scorePatternGuesses(guesses);
}

export async function evaluateArgumentPatterns(
  rows: readonly PatternUtterance[], catalog: PatternCatalog, maxTexts: number, llm: LLMClient, model?: string,
) {
  const scripts = catalog.scriptPatterns.map((pattern) => ({
    id: pattern.id,
    describe: (row: PatternUtterance) => row.opening ? pattern.position : `${pattern.exchange}\n${pattern.stress}`,
  }));
  const styles = catalog.reasoningStyles.map((pattern) => ({ id: pattern.id, describe: () => pattern.line }));
  return {
    scriptPattern: await measureAxis(rows, scripts, (row) => row.scriptId, maxTexts, llm, model),
    reasoningStyle: await measureAxis(rows, styles, (row) => row.styleId, maxTexts, llm, model),
  };
}
