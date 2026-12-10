import assert from "node:assert/strict";
import { test } from "node:test";
import { blindUtterance, evaluateArgumentPatterns } from "../../src/flow/argument-pattern-eval/discrimination.js";
import { measureNextChecks, scorePatternGuesses } from "../../src/flow/argument-pattern-eval/metrics.js";
import type { LLMInvokeArgs } from "../../src/persona-engine/llm/client.js";

test("scores a two-way probe without exposing the stored label or cast names", async () => {
  const prompts: string[] = [];
  const judged = await evaluateArgumentPatterns(
    [
      { text: blindUtterance("甲(先輩) は早いと言う", ["甲", "甲(先輩)"]), opening: true, scriptId: "until", styleId: null },
      { text: "ここで決めるのは早い", opening: false, scriptId: "until", styleId: null },
    ],
    { version: "test", scriptPatterns: [
      { id: "until", position: "条件を示す", exchange: "前提を問う", stress: "保留する" },
      { id: "always", position: "前例を挙げる", exchange: "前例で押す", stress: "同じ例を繰り返す" },
    ], reasoningStyles: [] },
    2,
    { async invoke({ prompt, conversationOnly }: LLMInvokeArgs) {
      assert.equal(conversationOnly, true);
      prompts.push(prompt);
      return { ok: true, text: prompts.length === 1 ? "1" : "判定不能 (候補 2)" };
    } },
  );
  assert.equal(prompts.length, 2);
  assert.match(prompts[0], /パターン 1\n条件を示す/);
  assert.match(prompts[1], /パターン 2\n前提を問う/);
  assert.doesNotMatch(prompts.join(""), /until|always|甲|先輩/);
  assert.deepEqual(judged.scriptPattern, { total: 2, correct: 1, abstained: 1, accuracy: 0.5 });
  assert.deepEqual(judged.reasoningStyle, scorePatternGuesses([]));
});

test("counts next checks and distinct categories, separating missing data from zero", () => {
  assert.deepEqual(measureNextChecks("# 次に確かめること\r\n- [実装] A\r\n- [実装] B\r\n- [事実] C\r\n# 別の欄\r\n- [リスク] D"),
    { count: 3, diversity: 2 });
  assert.deepEqual(measureNextChecks("# 次に確かめること\n該当なし"), { count: 0, diversity: 0 });
  assert.equal(measureNextChecks("旧形式の結論"), null);
});
