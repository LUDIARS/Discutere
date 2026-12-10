import { getConfig } from "../src/config.js";
import type { LLMClient } from "../src/persona-engine/llm/client.js";
import { AnthropicSdkClient } from "../src/persona-engine/llm/anthropic.js";
import { ClaudeCliClient } from "../src/persona-engine/llm/claude-cli.js";
import { LocalOpenAiClient } from "../src/persona-engine/llm/local-openai.js";

export function buildFlowEvalLlm(): LLMClient {
  const { llm } = getConfig();
  if (llm.backend === "local") {
    return new LocalOpenAiClient({
      baseUrl: llm.local.baseUrl,
      defaultModel: llm.local.model,
      apiKey: llm.local.apiKey,
      defaultTimeoutMs: llm.local.timeoutMs,
    });
  }
  if (llm.backend === "claude-cli") {
    return new ClaudeCliClient({
      defaultTimeoutMs: llm.claudeCliTimeoutMs,
      defaultModel: llm.model,
      gitBashPath: llm.gitBashPath,
    });
  }
  if (llm.anthropicApiKey) {
    return new AnthropicSdkClient({ apiKey: llm.anthropicApiKey, defaultModel: llm.model });
  }
  throw new Error("評価には LLM が必要です (llm.backend=local / claude-cli か ANTHROPIC_API_KEY)");
}
