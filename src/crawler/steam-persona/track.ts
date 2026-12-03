/**
 * Step 2 — 定期取得: 追跡アプリのレビューを増分取得し、アプリ×投稿者の出現を記録する。
 * spec/feature/crawler/STEAM-PERSONA.md §2-2。
 *
 * レビュー本文はここでは保存しない (出現の記録が目的)。本文の元データ化は
 * 横断検出後の集中収集 (collect) が担う。
 */

import { describeSteamFetchError, isSteamId64, type AppReviewEntry, type SteamFetchPorts } from "./ports.js";
import type { SteamPersonaStore } from "./store.js";
import { contract } from '../../flow/contracts/runtime.js'; /* augur-inject:import:97108de8 */
import augurContract_52aa2551 from '../../flow/contracts/steam-persona-tracking.contract.js'; /* augur-inject:contract-predicate:67ba41fa */

export interface TrackOptions {
  /** 1 アプリあたりの増分取得上限。 */
  maxReviewsPerApp: number;
  now: () => number;
  log?: (msg: string) => void;
}

export interface TrackResult {
  apps: number;
  sightings: number;
  failedApps: number;
}

/** @implements SPEC-STEAM-PERSONA-PIPELINE — 新規レビューの (app, SteamID64) 出現を記録する。 */
export async function trackAppReviews(
  ports: SteamFetchPorts,
  store: SteamPersonaStore,
  opts: TrackOptions
): Promise<TrackResult> {
  const apps = store.listApps();
  let sightings = 0;
  let failedApps = 0;

  for (const app of apps) {
    let reviews: AppReviewEntry[];
    try {
      reviews = await ports.fetchAppReviews({
        appId: app.appId,
        maxReviews: opts.maxReviewsPerApp,
        stopAtRecommendationId: app.lastRecommendationId ?? undefined,
      });
    } catch (error) {
      failedApps++;
      opts.log?.(`app ${app.appId} reviews fetch failed: ${describeSteamFetchError(error)}`);
      continue;
    }
    const at = opts.now();
    for (const r of reviews) {
      const steamId = r.author?.steamid;
      if (!steamId || !isSteamId64(steamId)) continue; // 匿名・不正 ID は横断同定の対象外
      store.addAuthorSighting({
        appId: app.appId,
        steamId,
        recommendationId: r.recommendationid,
        at,
      });
      sightings++;
    }
    // filter=recent の先頭 = 最新。次回はここで打ち切る。
    store.markAppChecked(app.appId, at, reviews[0]?.recommendationid);
    if (reviews.length > 0) opts.log?.(`app ${app.appId}: ${reviews.length} new reviews`);
  }

  return { apps: apps.length, sightings, failedApps };
}
// @ts-expect-error augur-inject
trackAppReviews = contract(trackAppReviews, { ...augurContract_52aa2551, contractId: 'C-12', mode: 'observe', sample: 1, where: 'src/crawler/steam-persona/track.ts:26', rule: 'contract-wrap', id: '52aa2551' }); /* augur-inject:contract-wrap:52aa2551 */
