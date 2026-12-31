// 意見調査の回答者の型 (tpl-survey-*) と遊び手の関心の一覧を Histrio から読み、版を固定した写しを作る。
// 関心の一覧は指示文 (軸の stakes) に使い、人格は Histrio につながらないときに使う (spec/feature/opinion-survey/DESIGN.md §3.2)。
//   HISTRIO_URL=http://127.0.0.1:4260 node scripts/snapshot-histrio-survey-personas.mjs
import { readFile, writeFile } from "node:fs/promises";

const base = process.env.HISTRIO_URL?.trim();
if (!base) throw new Error("HISTRIO_URL を指定してください。");
const { standpoint, templates } = JSON.parse(await readFile(new URL("../data/opinion-survey/persona-templates.json", import.meta.url), "utf8"));
const round = (value) => Math.round(value * 1e4) / 1e4;
async function read(path) {
  const response = await fetch(new URL(path, base), { signal: AbortSignal.timeout(1500) });
  if (!response.ok) throw new Error(`${path}: HTTP ${response.status}`);
  return response.json();
}

const catalog = await read(`/v1/concerns/${standpoint}`);
const concerns = catalog.concerns.map(({ id, label, meaning }) => ({ id, label, meaning }));
// サーバはこの写しを必ず読む。欠けた写しで調査が止まらないよう、書く前に止める。
if (concerns.length === 0 || new Set(concerns.map(({ id }) => id)).size !== concerns.length ||
    !concerns.every((concern) => Object.values(concern).every((value) => typeof value === "string" && value.trim())))
  throw new Error("関心の一覧に、欠けた項目または重複があります");
const ids = JSON.stringify(concerns.map(({ id }) => id));
const personas = [];
for (const { id, name } of templates) {
  const { opinion_engine: engine, constitution } = await read(`/v1/personas/${id}/profile?namespace=di`);
  // 古い Histrio は standpoint を黙って捨てる。作り手の人格を遊び手として写さないよう、立場と版の両方を見る。
  if (engine !== "experience" || constitution.standpoint !== standpoint || constitution.catalog_version !== catalog.version)
    throw new Error(`${id}: 経験エンジンの ${standpoint} の人格ではありません。型を登録し直してください`);
  if (JSON.stringify(constitution.concerns.map((concern) => concern.id)) !== ids) throw new Error(`${id}: 関心の一覧が合いません`);
  personas.push({
    id, name, rigidity: round(constitution.rigidity),
    concerns: constitution.concerns.map(({ id: concern, seek, guard, scar }) =>
      ({ id: concern, seek: round(seek), guard: round(guard), ...(scar ? { scar: round(scar) } : {}) })),
  });
}
const lines = (items) => items.map((item) => `    ${JSON.stringify(item)}`).join(",\n");
const text = `{\n  "version": ${JSON.stringify(catalog.version)},\n  "standpoint": ${JSON.stringify(standpoint)},\n` +
  `  "source": "Histrio の遊び手の関心の一覧と、経験エンジンの profile の写し。scripts/snapshot-histrio-survey-personas.mjs で作る",\n` +
  `  "concerns": [\n${lines(concerns)}\n  ],\n  "personas": [\n${lines(personas)}\n  ]\n}\n`;
await writeFile(new URL("../data/opinion-survey/histrio-experience.json", import.meta.url), text);
console.log(`${personas.length} 体と関心 ${concerns.length} 個を写しました (${catalog.version})`);
