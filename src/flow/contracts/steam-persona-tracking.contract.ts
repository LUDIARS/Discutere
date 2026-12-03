import type { TrackResult } from "../../crawler/steam-persona/track.js";

export default {
  post(result: TrackResult): true | string {
    if (!Number.isInteger(result.failedApps) || result.failedApps < 0 || result.failedApps > result.apps) {
      return "Tracking must count failed apps within the attempted apps";
    }
    if (result.failedApps === result.apps && result.sightings !== 0) {
      return "Tracking without a successful app fetch must not add sightings";
    }
    return true;
  },
};
