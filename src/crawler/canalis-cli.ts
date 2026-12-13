/**
 * Canalis C++ 版の実行ファイル `canalis` を子プロセスで呼ぶ境界 (運用スクリプト用)。
 *
 * 実行ファイルは env CANALIS_BIN (無ければ PATH の `canalis`)。Canalis の GitHub Release の実行ファイルを置く。
 * 引数は配列で渡し、シェルを通さない。config は秘密 (YouTube の API キー等) を含みうるので、
 * コマンドラインではなく一時ファイル (`--config @file`、作った直後に消す) で渡す。
 * 出力は 1 行 1 件の JSON (spec: lib/canalis/spec/interface/cli.md)。
 */

import { spawn } from "node:child_process";
import { mkdtemp, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";

/** Canalis の RawRecord (lib/canalis/spec/data/raw-record.md) の写し。 */
export type RawRecord = {
  source: string;
  sourceId: string;
  fetchedAt: string;
  url?: string;
  title?: string;
  text?: string;
  raw: unknown;
  meta?: Record<string, unknown>;
};

/** Canalis の KgBatch の写し (Di の ② Transform の出力)。 */
export type KgBatch = {
  kind: "kg";
  nodes: Array<{ label: string; key: string; props?: Record<string, unknown> }>;
  edges: Array<{
    label: string;
    from: { label: string; key: string };
    to: { label: string; key: string };
    props?: Record<string, unknown>;
  }>;
};

/** Canalis の Transform の写し。 */
export interface Transform<O> {
  readonly name: string;
  run(records: RawRecord[]): Promise<O[]>;
}

export interface CanalisCliOptions {
  /** 実行ファイル (既定: env CANALIS_BIN → "canalis")。 */
  bin?: string;
  /** 期限 ms (既定 30 分)。 */
  timeoutMs?: number;
  /** 標準出力の上限バイト (既定 256 MiB)。 */
  maxOutputBytes?: number;
}

const DEFAULT_TIMEOUT_MS = 30 * 60_000;
const DEFAULT_MAX_OUTPUT = 256 * 1024 * 1024;
const MAX_STDERR = 64 * 1024;

export function canalisBin(bin?: string): string {
  return bin ?? (process.env.CANALIS_BIN?.trim() || "canalis");
}

/** canalis を引数で起動し、標準出力を返す。終了コードが 0 でなければ標準エラーの末尾を付けて投げる。 */
export function runCanalis(args: string[], opts: CanalisCliOptions = {}): Promise<string> {
  const bin = canalisBin(opts.bin);
  const timeoutMs = opts.timeoutMs ?? DEFAULT_TIMEOUT_MS;
  const maxOutput = opts.maxOutputBytes ?? DEFAULT_MAX_OUTPUT;
  return new Promise((resolve, reject) => {
    const child = spawn(bin, args, { stdio: ["ignore", "pipe", "pipe"], windowsHide: true });
    const out: Buffer[] = [];
    let outBytes = 0;
    let err = "";
    let failure: Error | null = null;
    const timer = setTimeout(() => {
      failure = new Error(`canalis timed out after ${timeoutMs}ms: ${args[0] ?? ""}`);
      child.kill();
    }, timeoutMs);
    child.stdout.on("data", (chunk: Buffer) => {
      outBytes += chunk.length;
      if (outBytes > maxOutput) {
        failure ??= new Error(`canalis output exceeded ${maxOutput} bytes: ${args[0] ?? ""}`);
        child.kill();
        return;
      }
      out.push(chunk);
    });
    child.stderr.on("data", (chunk: Buffer) => {
      err = (err + chunk.toString("utf8")).slice(-MAX_STDERR);
    });
    child.on("error", (error: NodeJS.ErrnoException) => {
      clearTimeout(timer);
      reject(
        error.code === "ENOENT"
          ? new Error(`Canalis executable not found (${bin}). Set CANALIS_BIN to the canalis binary from the Canalis release`)
          : error,
      );
    });
    child.on("close", (code) => {
      clearTimeout(timer);
      if (failure) return reject(failure);
      if (code !== 0) return reject(new Error(`canalis ${args[0] ?? ""} exited ${code}: ${err.trim()}`));
      resolve(Buffer.concat(out).toString("utf8"));
    });
  });
}

/** `canalis crawl <adapter> --config @<一時ファイル>` を実行し、RawRecord の配列を返す。 */
export async function crawlWithCanalis(
  adapter: string,
  config: Record<string, unknown>,
  opts: CanalisCliOptions = {},
): Promise<RawRecord[]> {
  const dir = await mkdtemp(join(tmpdir(), "di-canalis-"));
  const file = join(dir, "config.json");
  try {
    await writeFile(file, JSON.stringify(config), { encoding: "utf8", mode: 0o600 });
    return parseJsonLines(await runCanalis(["crawl", adapter, "--config", `@${file}`], opts)) as RawRecord[];
  } finally {
    await rm(dir, { recursive: true, force: true });
  }
}

/** 1 行 1 件の JSON を読む (空行は飛ばす)。 */
export function parseJsonLines(text: string): unknown[] {
  return text
    .split(/\r?\n/)
    .filter((line) => line.trim().length > 0)
    .map((line) => JSON.parse(line) as unknown);
}
