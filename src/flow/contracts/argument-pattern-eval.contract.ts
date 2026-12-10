import type { PatternGuess, PatternScore } from "../argument-pattern-eval/metrics.js";

export default {
  post(result: PatternScore, guesses: readonly PatternGuess[]): true | string {
    const correct = guesses.filter(({ expected, answer }) => expected === answer).length;
    return result.total === guesses.length && result.correct === correct &&
      result.abstained === guesses.filter(({ answer }) => answer === null).length &&
      result.accuracy === (guesses.length ? correct / guesses.length : null)
      ? true : "判別結果の件数または正答率が入力と一致しない";
  },
};
