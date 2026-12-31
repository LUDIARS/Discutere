#pragma once
// 二段階の評価で LLM に聞くところ (spec TWO-STAGE.md §3)。1 候補につき 2 回 (初見のカード・仕様の読み取り)。
// 人格の数だけ呼ばない。人格に依らない「何が見えるか・何が起きるか」だけを読ませ、好き嫌いは計算で出す。
#include <optional>
#include <string>
#include <vector>

#include "base/json.hpp"
#include "opinion_survey/engagement.hpp"
#include "opinion_survey/json_asker.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 比べる候補 1 つ。どの候補にも同じ 3 つを渡させ、見せる条件をそろえる。 */
struct EngagementCandidate {
    std::string id;
    std::string label;
    /** グラフィック・キービジュアルを言葉にしたもの。 */
    std::string visual;
    std::string pitch;
    std::string spec;
    std::string specVersion;
};

/** quote が source からの書き抜きか。空白と改行の違いは無視する。8 字より短いものは、1 文まるごとのときだけ認める。 */
bool quoted_from(const std::string& quote, const std::string& source);

/** 検査しながら読む。書き抜きが元の文に無ければ std::runtime_error。保存した JSON もここで読む。 */
FirstLookCard card_from_json(const Json& json, const EngagementCandidate& candidate, const std::vector<ConcernInfo>& concerns);
SpecReading reading_from_json(const Json& json, const EngagementCandidate& candidate, const std::vector<ConcernInfo>& concerns);
Json to_json(const FirstLookCard& card);
Json to_json(const SpecReading& reading);

class EngagementElicitor {
public:
    EngagementElicitor(persona_engine::LLMClient& llm, std::optional<std::string> model, std::vector<ConcernInfo> concerns,
                       int max_calls = static_cast<int>(ENGAGEMENT_MAX_CANDIDATES) * 4)
        : asker_(llm, std::move(model), max_calls), concerns_(std::move(concerns)) {}

    /** 画面の説明とコンセプトだけを見せる。候補の名前・議題・仕様は見せない。 */
    FirstLookCard read_first_look(const EngagementCandidate& candidate);
    /** 仕様に書かれている体験の場面だけを並べさせる。 */
    SpecReading read_spec(const EngagementCandidate& candidate);
    const CallStats& stats() const { return asker_.stats(); }

private:
    JsonAsker asker_;
    std::vector<ConcernInfo> concerns_;
};

} // namespace di::opinion_survey
