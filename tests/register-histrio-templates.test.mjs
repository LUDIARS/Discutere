import assert from "node:assert/strict";
import { execFile } from "node:child_process";
import { copyFile, mkdir, mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { promisify } from "node:util";

const run = promisify(execFile);
const script = fileURLToPath(new URL("../scripts/register-histrio-templates.mjs", import.meta.url));

test("registration upserts only the versioned templates in the Di namespace", async () => {
  const { version, templates } = JSON.parse(await readFile(new URL("../data/debater-templates.json", import.meta.url), "utf8"));
  assert.ok(version);
  assert.equal(templates.length, 12);
  const countsBy = (key) => {
    const counts = new Map();
    for (const template of templates) counts.set(template[key], (counts.get(template[key]) ?? 0) + 1);
    return counts;
  };
  assert.deepEqual(countsBy("script_pattern"), new Map([
    ["after", 2], ["almost", 2], ["always", 2], ["never", 2], ["until", 2], ["open_ended", 2],
  ]));
  assert.deepEqual(countsBy("driver"), new Map([
    ["perfect", 2], ["please", 3], ["try-hard", 3], ["hurry", 2], ["be-strong", 2],
  ]));

  const requests = [];
  const stored = new Map();
  const server = createServer(async (request, response) => {
    try {
      const chunks = [];
      for await (const chunk of request) chunks.push(chunk);
      const body = JSON.parse(Buffer.concat(chunks).toString("utf8"));
      requests.push({ method: request.method, url: request.url, body });
      stored.set(body.id, body);
      response.writeHead(200).end();
    } catch {
      response.writeHead(400).end();
    }
  });
  await new Promise((resolve, reject) => {
    server.once("error", reject);
    server.listen(0, "127.0.0.1", resolve);
  });
  try {
    const env = {
      HISTRIO_URL: "http://127.0.0.1:" + server.address().port,
      DATABASE_PATH: "missing-pool-database/should-never-be-opened.db",
    };
    for (let i = 0; i < 2; i++) await run(process.execPath, [script], { env, timeout: 25_000 });
  } finally {
    await new Promise((resolve, reject) => server.close((error) => error ? reject(error) : resolve()));
  }

  const expected = templates.map(({ id, name, description, speech_style, traits, script_pattern, histrio_seed }) => ({
    method: "POST", url: "/v1/personas?namespace=di",
    body: { id, name, description, speech_style, traits, script_pattern_id: script_pattern, seed: histrio_seed },
  }));
  assert.deepEqual(requests, [...expected, ...expected]);
  assert.equal(stored.size, templates.length);
  assert.ok([...stored.keys()].every((id) => id.startsWith("tpl-")));
});

test("--survey registers the respondent types with the experience engine", async () => {
  const { templates } = JSON.parse(await readFile(new URL("../data/opinion-survey/persona-templates.json", import.meta.url), "utf8"));
  assert.equal(templates.length, 48);
  const requests = [];
  const server = createServer(async (request, response) => {
    const chunks = [];
    for await (const chunk of request) chunks.push(chunk);
    requests.push({ url: request.url, body: JSON.parse(Buffer.concat(chunks).toString("utf8")) });
    response.writeHead(200).end();
  });
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  try {
    await run(process.execPath, [script, "--survey"], {
      env: { HISTRIO_URL: "http://127.0.0.1:" + server.address().port }, timeout: 25_000,
    });
  } finally {
    await new Promise((resolve) => server.close(resolve));
  }
  assert.deepEqual(requests, templates.map(({ id, name, description, histrio_seed }) => ({
    url: "/v1/personas?namespace=di",
    body: { id, name, description, seed: histrio_seed, opinion_engine: "experience", standpoint: "player" },
  })));
  assert.ok(templates.every(({ id }) => id.startsWith("tpl-survey-")));
  await assert.rejects(run(process.execPath, [script, "--other"], { env: { HISTRIO_URL: "http://127.0.0.1:1" } }));
});

// 写しと型を書き換えて試すため、スクリプトとデータを一時フォルダへ置いて動かす。
async function sandbox(use) {
  const root = await mkdtemp(join(tmpdir(), "histrio-survey-"));
  try {
    await mkdir(join(root, "scripts"));
    await mkdir(join(root, "data/opinion-survey"), { recursive: true });
    for (const file of ["scripts/register-histrio-templates.mjs", "scripts/snapshot-histrio-survey-personas.mjs",
      "data/opinion-survey/persona-templates.json", "data/opinion-survey/histrio-experience.json"])
      await copyFile(fileURLToPath(new URL(`../${file}`, import.meta.url)), join(root, file));
    await use(root);
  } finally {
    await rm(root, { recursive: true, force: true });
  }
}

test("--survey refuses types that are not players", async () => {
  await sandbox(async (root) => {
    const path = join(root, "data/opinion-survey/persona-templates.json");
    const { standpoint, ...catalog } = JSON.parse(await readFile(path, "utf8"));
    assert.equal(standpoint, "player");
    await writeFile(path, JSON.stringify(catalog));
    await assert.rejects(run(process.execPath, [join(root, "scripts/register-histrio-templates.mjs"), "--survey"],
      { env: { HISTRIO_URL: "http://127.0.0.1:1" } }), /遊び手/);
  });
});

test("the snapshot is written only from a complete player catalog", async () => {
  await sandbox(async (root) => {
    const copy = join(root, "data/opinion-survey/histrio-experience.json");
    const before = await readFile(copy, "utf8");
    const { version, standpoint, concerns, personas } = JSON.parse(before);
    let served = { version, concerns }, stance = standpoint;
    const server = createServer((request, response) => {
      const { pathname } = new URL(request.url, "http://localhost");
      const persona = personas.find(({ id }) => pathname === `/v1/personas/${id}/profile`);
      const body = persona
        ? { opinion_engine: "experience", constitution: { standpoint: stance, catalog_version: version, ...persona } }
        : pathname === "/v1/concerns/player" ? served : null;
      response.writeHead(body ? 200 : 404, { "Content-Type": "application/json" }).end(JSON.stringify(body));
    });
    await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
    const snapshot = () => run(process.execPath, [join(root, "scripts/snapshot-histrio-survey-personas.mjs")],
      { env: { HISTRIO_URL: "http://127.0.0.1:" + server.address().port }, timeout: 25_000 });
    try {
      const { meaning, ...unexplained } = concerns[0];
      assert.ok(meaning);
      for (const broken of [[], [...concerns, concerns[0]], [unexplained, ...concerns.slice(1)]]) {
        served = { version, concerns: broken };
        await assert.rejects(snapshot(), /欠けた項目または重複/);
      }
      served = { version, concerns };
      stance = undefined;
      await assert.rejects(snapshot(), /登録し直してください/);
      stance = "player";
      served = { version: "other", concerns };
      await assert.rejects(snapshot(), /登録し直してください/);
      assert.equal(await readFile(copy, "utf8"), before);
      served = { version, concerns };
      await writeFile(copy, "{}");
      await snapshot();
      assert.deepEqual(JSON.parse(await readFile(copy, "utf8")), JSON.parse(before));
    } finally {
      await new Promise((resolve) => server.close(resolve));
    }
  });
});
