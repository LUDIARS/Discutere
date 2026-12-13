/**
 * steam-persona の取得層 (SteamFetchPorts) を Canalis の実行ファイルで束ねる。
 *
 *   新作一覧        canalis crawl steam-new-releases   (RawRecord.raw = {appId, title, url, releaseText?})
 *   総レビュー数    canalis steam-review-summary        (query_summary の total_reviews)
 *   アプリ別レビュー canalis crawl steam-app-reviews    (RawRecord.raw = appreviews API のレビュー 1 件そのまま)
 *   ユーザ別レビュー canalis crawl steam-user-reviews   (RawRecord.raw = {steamId, appId, recommended?, text, ...})
 */

import { crawlWithCanalis, runCanalis, type CanalisCliOptions } from "../canalis-cli.js";
import type { AppReviewEntry, NewReleaseEntry, SteamFetchPorts, UserReviewEntry } from "./ports.js";

export function canalisSteamPorts(cli: CanalisCliOptions = {}): SteamFetchPorts {
  return {
    fetchNewReleases: async ({ maxApps }) =>
      (await crawlWithCanalis("steam-new-releases", { maxApps }, cli)).map((r) => r.raw as NewReleaseEntry),
    fetchTotalReviews: async (appId) => {
      const out = await runCanalis(["steam-review-summary", "--app-id", String(appId)], cli);
      const summary = JSON.parse(out.trim() || "{}") as { total_reviews?: unknown };
      return typeof summary.total_reviews === "number" ? summary.total_reviews : 0;
    },
    fetchAppReviews: async ({ appId, maxReviews, stopAtRecommendationId }) =>
      (await crawlWithCanalis("steam-app-reviews", { appId, maxReviews, stopAtRecommendationId }, cli)).map(
        (r) => r.raw as AppReviewEntry,
      ),
    fetchUserReviews: async ({ steamId }) =>
      (await crawlWithCanalis("steam-user-reviews", { steamId }, cli)).map((r) => r.raw as UserReviewEntry),
  };
}
