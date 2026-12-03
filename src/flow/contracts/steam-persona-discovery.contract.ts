import type { DiscoverResult } from "../../crawler/steam-persona/discover.js";

export default {
  post(result: DiscoverResult): true | string {
    if (typeof result.discoveryFailed !== "boolean") return "Discovery must expose whether search failed";
    if (result.discoveryFailed && result.scanned !== 0) return "Failed search must expose no results";
    if (result.failedSummaryApps < 0 || result.tracked < 0 || result.tracked + result.failedSummaryApps > result.scanned) {
      return "Only successfully fetched summaries can be counted as newly tracked";
    }
    return true;
  },
};
