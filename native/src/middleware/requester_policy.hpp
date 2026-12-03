#pragma once
// @spec spec/feature/requester-owner-only.md — 議論の依頼主を本人に限る判定。
//
// Discutere の LLM は運用者本人のサブスクリプションで動くので、議論を起こす・進める操作 (依頼) は
// 許可した利用者 ID だけに限る。受信境界 (Discord の ForumEventGate・Slack の router) から呼ぶ純関数。
// 許可リストが空なら誰も通さない (fail closed)。
#include <optional>
#include <string>
#include <vector>

namespace di::middleware {

class RequesterPolicy {
public:
    RequesterPolicy() = default;
    /** 前後の空白を除き、空の ID は捨てる。 */
    explicit RequesterPolicy(const std::vector<std::string>& ids);

    /** 依頼主として許可された ID なら true。ID なし・空・未登録は false。 */
    [[nodiscard]] bool allows(const std::optional<std::string>& user_id) const;
    /** 許可された ID が 1 つも無い (= 全拒否)。 */
    [[nodiscard]] bool empty() const noexcept { return ids_.empty(); }
    [[nodiscard]] const std::vector<std::string>& ids() const noexcept { return ids_; }

private:
    std::vector<std::string> ids_;
};

/** 依頼主の設定 (requesterIds) が空なら同じプラットフォームの adminIds を使う。両方空なら全拒否の判定。 */
RequesterPolicy resolve_requester_policy(const std::vector<std::string>& requester_ids, const std::vector<std::string>& admin_ids);

} // namespace di::middleware
