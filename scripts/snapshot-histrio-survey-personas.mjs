// 意見調査の回答者の型 (tpl-survey-*) を Histrio から読み、版を固定した写しを作る。
// 写しは Histrio につながらないときだけ使う (spec/feature/opinion-survey/DESIGN.md §3.2)。
//   HISTRIO_URL=http://127.0.0.1:4260 node scripts/snapshot-histrio-survey-personas.mjs
import { readFile, writeFile } from "node:fs/promises";

const base = process.env.HISTRIO_URL?.trim();
if (!base) throw new Error("HISTRIO_URL を指定してください。");
const { templates } = JSON.parse(await readFile(new URL("../data/opinion-survey/persona-templates.json", import.meta.url), "utf8"));
const round = (value) => Math.round(value * 1e4) / 1e4;
const personas = [];
let version = "";
for (const { id, name } of templates) {
  const response = await fetch(new URL(`/v1/personas/${id}/profile?namespace=di`, base), { signal: AbortSignal.timeout(1500) });
  if (!response.ok) throw new Error(`${id}: HTTP ${response.status}`);
  const { opinion_engine: engine, constitution } = await response.json();
  if (engine !== "experience") throw new Error(`${id}: 経験エンジンの人格ではありません`);
  version = constitution.catalog_version;
  personas.push({
    id, name, rigidity: round(constitution.rigidity),
    concerns: constitution.concerns.map(({ id: concern, seek, guard }) => ({ id: concern, seek: round(seek), guard: round(guard) })),
  });
}
const body = personas.map((p) => `    ${JSON.stringify(p)}`).join(",\n");
const text = `{\n  "version": ${JSON.stringify(version)},\n  "source": "Histrio の経験エンジンの profile の写し。Histrio に接続できないときだけ使う",\n  "personas": [\n${body}\n  ]\n}\n`;
await writeFile(new URL("../data/opinion-survey/histrio-experience.json", import.meta.url), text);
console.log(`${personas.length} 体を写しました (${version})`);
