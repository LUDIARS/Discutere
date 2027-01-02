#pragma once

#include <map>
#include <string>

#include "base/sqlite.hpp"
#include "playtest/proposal_client.hpp"

namespace di::playtest {

struct ProposalDestination {
    std::string baseUrl;
    /** game_id が projectsByGame に無いときの送り先。 */
    std::string projectCode;
    /** game_id → Concordia のプロジェクトコード。 */
    std::map<std::string, std::string> projectsByGame = {};
};

/** 送り先のプロジェクト: game_id の表 → 既定の projectCode の順。 */
std::string proposal_project_for(const ProposalDestination& destination, const std::string& game_id);

void ensure_proposal_outbox(sql::Database& db);
void enqueue_playtest_proposal(sql::Database& db, const std::string& gap_id, const std::string& summary, std::int64_t now);
/** playtest-voices 以外の議論の収束を kind=discussion-concluded で積む (Concordia CC-MGMT-02)。
 *  playtest-voices 由来は improvement_proposal が正なので積まない。 */
void enqueue_discussion_concluded(sql::Database& db, const std::string& gap_id, const std::string& summary, std::int64_t now);
void deliver_next_proposal(sql::Database& db, const ProposalDestination& destination, std::int64_t now,
                           const ProposalFetch& fetch = http::fetch);

} // namespace di::playtest
