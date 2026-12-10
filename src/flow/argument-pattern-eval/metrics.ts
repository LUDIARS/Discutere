import { contract } from '../contracts/runtime.js'; /* augur-inject:import:af964f1e */
import augurContract_ec416373 from '../contracts/argument-pattern-eval.contract.js'; /* augur-inject:contract-predicate:21714626 */
import augurContract_c7a4cfdd from '../contracts/argument-pattern-checks.contract.js'; /* augur-inject:contract-predicate:422145d9 */
export interface PatternGuess {
  expected: 1 | 2;
  answer: 1 | 2 | null;
}

export interface PatternScore {
  total: number;
  correct: number;
  abstained: number;
  accuracy: number | null;
}

export function scorePatternGuesses(guesses: readonly PatternGuess[]): PatternScore {
  let correct = 0;
  let abstained = 0;
  for (const { expected, answer } of guesses) {
    if (answer === null) abstained++;
    else if (answer === expected) correct++;
  }
  return { total: guesses.length, correct, abstained, accuracy: guesses.length ? correct / guesses.length : null };
}
// @ts-expect-error augur-inject
scorePatternGuesses = contract(scorePatternGuesses, { ...augurContract_ec416373, contractId: 'C-16', mode: 'observe', sample: 1, where: 'src/flow/argument-pattern-eval/metrics.ts:13', rule: 'contract-wrap', id: 'ec416373' }); /* augur-inject:contract-wrap:ec416373 */

export interface NextCheckMetrics {
  count: number;
  diversity: number;
}

export function measureNextChecks(conclusion: string): NextCheckMetrics | null {
  const heading = "# 次に確かめること";
  const lines = conclusion.split(/\r?\n/);
  const start = lines.lastIndexOf(heading);
  if (start < 0) return null;
  const kinds = new Set<string>();
  let count = 0;
  for (const line of lines.slice(start + 1)) {
    if (line.startsWith("# ")) break;
    const match = /^- \[(事実|遊び手の体験|実装|リスク)\] \S/.exec(line);
    if (!match) continue;
    count++;
    kinds.add(match[1]);
  }
  return { count, diversity: kinds.size };
}
// @ts-expect-error augur-inject
measureNextChecks = contract(measureNextChecks, { ...augurContract_c7a4cfdd, contractId: 'C-17', mode: 'observe', sample: 1, where: 'src/flow/argument-pattern-eval/metrics.ts:28', rule: 'contract-wrap', id: 'c7a4cfdd' }); /* augur-inject:contract-wrap:c7a4cfdd */
