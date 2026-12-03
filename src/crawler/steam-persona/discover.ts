/**
 * Step 1 — 新作発見: store 検索の新作からレビュー総数が閾値以上のものを追跡対象に登録する。
 * spec/feature/crawler/STEAM-PERSONA.md §2-1。
 */

import { describeSteamFetchError, type NewReleaseEntry, type SteamFetchPorts } from "./ports.js";
import type { SteamPersonaStore } from "./store.js";
import { contract } from '../../flow/contracts/runtime.js'; /* augur-inject:import:2e88909e */
import augurContract_1d192320 from '../../flow/contracts/steam-persona-discovery.contract.js'; /* augur-inject:contract-predicate:f44e25e8 */

export interface DiscoverOptions {
  /** 新作一覧から見る件数。 */
  maxApps: number;
  /** 追跡登録するレビュー総数の下限 (これを超えるもの)。 */
  minTotalReviews: number;
  now: () => number;
  log?: (msg: string) => void;
}

export interface DiscoverResult {
  scanned: number;
  tracked: number;
  discoveryFailed: boolean;
  failedSummaryApps: number;
}

/** @implements SPEC-STEAM-PERSONA-PIPELINE — 新作をスキャンし、閾値超えを追跡登録する。 */
export async function discoverNewReleases(
  ports: SteamFetchPorts,
  store: SteamPersonaStore,
  opts: DiscoverOptions
): Promise<DiscoverResult> {
  let entries: NewReleaseEntry[];
  try {
    entries = await ports.fetchNewReleases({ maxApps: opts.maxApps });
  } catch (error) {
    opts.log?.(`new releases fetch failed: ${describeSteamFetchError(error)}`);
    return { scanned: 0, tracked: 0, discoveryFailed: true, failedSummaryApps: 0 };
  }
  const known = new Set(store.listApps().map((a) => a.appId));
  let tracked = 0;
  let failedSummaryApps = 0;

  for (const entry of entries) {
    // 既追跡アプリの総数更新は track 側の周回で行う。ここでは新規判定のみ (API 呼び出し節約)。
    if (known.has(entry.appId)) continue;
    let total: number;
    try {
      total = await ports.fetchTotalReviews(entry.appId);
    } catch (error) {
      failedSummaryApps++;
      opts.log?.(`app ${entry.appId} review summary fetch failed: ${describeSteamFetchError(error)}`);
      continue;
    }
    if (total <= opts.minTotalReviews) continue;
    store.upsertApp({ appId: entry.appId, title: entry.title, totalReviews: total, at: opts.now() });
    tracked++;
    opts.log?.(`track app ${entry.appId} "${entry.title}" (${total} reviews)`);
  }

  return { scanned: entries.length, tracked, discoveryFailed: false, failedSummaryApps };
}
// @ts-expect-error augur-inject
discoverNewReleases = contract(discoverNewReleases, { ...augurContract_1d192320, contractId: 'C-11', mode: 'observe', sample: 1, where: 'src/crawler/steam-persona/discover.ts:26', rule: 'contract-wrap', id: '1d192320' }); /* augur-inject:contract-wrap:1d192320 */
