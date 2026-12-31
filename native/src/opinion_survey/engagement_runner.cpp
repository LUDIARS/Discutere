#include "opinion_survey/engagement_runner.hpp"

#include <algorithm>
#include <stdexcept>

#include "base/log.hpp"
#include "base/strings.hpp"
#include "opinion_survey/engagement_json.hpp"
#include "opinion_survey/store.hpp"

namespace di::opinion_survey {
namespace {

constexpr std::int64_t kMaxVisual = 4000, kMaxPitch = 2000, kMaxSpec = 30'000;

/** 長すぎる資料は黙って切らずに断る (切った後ろの場面が「書かれていない」になるため)。 */
std::string document(const Json& object, std::string_view key, const std::string& name, std::int64_t max) {
    const auto text = str::trim(json_string(object, key));
    if (text.empty()) throw std::runtime_error(name + "を入力してください");
    if (str::js_slice(text, 0, max) != text) throw std::runtime_error(name + "は " + std::to_string(max) + " 字までです");
    return text;
}

} // namespace

Json normalize_engagement_request(const Json& body) {
    if (!body.is_object()) throw std::runtime_error("JSON オブジェクトを送ってください");
    const auto topic = str::js_slice(str::trim(str::collapse_whitespace(json_string(body, "topic"))), 0, 400);
    if (topic.empty()) throw std::runtime_error("議題を入力してください");
    const auto& given = json_array(body, "candidates");
    if (given.empty() || given.size() > ENGAGEMENT_MAX_CANDIDATES)
        throw std::runtime_error("候補は 1〜" + std::to_string(ENGAGEMENT_MAX_CANDIDATES) + " 件にしてください");
    Json candidates = Json::array();
    for (std::size_t i = 0; i < given.size(); ++i) {
        const std::string fallback = std::string("候補 ") + static_cast<char>('A' + i);
        auto label = str::js_slice(str::trim(str::collapse_whitespace(json_string(given[i], "label"))), 0, 60);
        // 名前が無いか、ほかの候補と同じだと、結果のどちらの話か分からない。
        if (label.empty()) label = fallback;
        else if (std::ranges::any_of(candidates, [&](const Json& c) { return json_string(c, "label") == label; })) label += " (" + fallback + ")";
        candidates.push_back({{"id", std::string(1, static_cast<char>('a' + i))},
                              {"label", label},
                              {"visual", document(given[i], "visual", label + " の画面の説明", kMaxVisual)},
                              {"concept", document(given[i], "concept", label + " のコンセプト", kMaxPitch)},
                              {"spec", document(given[i], "spec", label + " の仕様", kMaxSpec)},
                              {"specVersion", str::js_slice(str::trim(json_string(given[i], "specVersion")), 0, 60)}});
    }
    // 誰を深く分析するか。黙って既定に戻すと、頼んだ評価と違う結果を読ませることになる。
    const auto mode = mode_from(json_string(body, "mode", mode_id(DEFAULT_ENGAGEMENT_MODE)));
    if (!mode || *mode == EngagementMode::first_only) throw std::runtime_error("mode は all_deep (全員) か two_stage (二段階) にしてください");
    return {{"topic", topic}, {"candidates", candidates}, {"mode", mode_id(*mode)}, {"compare", json_bool(body, "compare")}};
}

std::vector<EngagementCandidate> engagement_candidates(const Json& request) {
    std::vector<EngagementCandidate> out;
    for (const auto& c : json_array(request, "candidates"))
        out.push_back({json_string(c, "id"), json_string(c, "label"), json_string(c, "visual"), json_string(c, "concept"), json_string(c, "spec"),
                       json_string(c, "specVersion")});
    return out;
}

namespace {

/** 同じ資料は 1 回だけ読ませる。初見が同じ候補には同じカードを使う (遊びだけが違う比較で、読み取りの揺れを差にしない)。 */
std::vector<Candidate> read_candidates(const std::vector<EngagementCandidate>& given, EngagementElicitor& elicitor) {
    std::vector<Candidate> out;
    for (std::size_t c = 0; c < given.size(); ++c) {
        Candidate item{given[c].id, given[c].label, given[c].specVersion, {}, {}};
        const auto same = [&](const auto& matches) {
            const auto it = std::find_if(given.begin(), given.begin() + static_cast<std::ptrdiff_t>(c), matches);
            return static_cast<std::size_t>(it - given.begin());
        };
        const auto look = same([&](const EngagementCandidate& g) { return g.visual == given[c].visual && g.pitch == given[c].pitch; });
        item.card = look < c ? out[look].card : elicitor.read_first_look(given[c]);
        const auto spec = same([&](const EngagementCandidate& g) { return g.spec == given[c].spec; });
        item.reading = spec < c ? out[spec].reading : elicitor.read_spec(given[c]);
        out.push_back(std::move(item));
    }
    return out;
}

void run(const SurveyRow& row, const EngagementDeps& deps) {
    if (!deps.llm) throw std::runtime_error("LLM が設定されていません");
    if (!deps.loadConcerns || !deps.loadPersonas) throw std::runtime_error("人格が設定されていません");
    const auto concerns = deps.loadConcerns();
    const auto personas = deps.loadPersonas();
    const auto panel = build_panel(personas.traits, deps.options.seed);
    EngagementElicitor elicitor(*deps.llm, deps.model, concerns);
    const auto candidates = read_candidates(engagement_candidates(row.request), elicitor);

    const bool compare = json_bool(row.request, "compare");
    const auto mode = mode_from(json_string(row.request, "mode")).value_or(DEFAULT_ENGAGEMENT_MODE);
    Json json, conditions = nullptr;
    const auto evaluate_with = [&](const EvaluateFn& evaluate) {
        const auto result = analyze_engagement(panel, candidates, evaluate, deps.options, mode);
        json = engagement_result_json(panel, candidates, result, deps.options, concerns);
        if (compare) conditions = conditions_json(compare_conditions(panel, candidates, evaluate, deps.options), candidates);
    };
    // 全部を Histrio に聞けたときだけ Histrio の答えとする。1 回でも聞けなければ、混ぜずに全部を写しで計算し直す。
    std::string source, note;
    auto stats = std::make_shared<EvaluateStats>();
    try {
        const auto remote = deps.remote ? deps.remote(panel.experiences, panel.experiences.front().version, stats) : EvaluateFn{};
        if (!remote) throw std::runtime_error("HISTRIO_URL が未設定");
        evaluate_with(remote);
        source = "histrio";
    } catch (const std::exception& e) {
        note = e.what();
        *stats = {};
        conditions = nullptr;
        evaluate_with(local_evaluator(panel.experiences));
        source = "bundled";
    }
    json["conditions"] = conditions;
    json["evaluator"] = {{"source", source}, {"note", note}, {"catalog", panel.experiences.front().version}, {"requests", stats->requests}};
    json["personas"] = {{"experiences", panel.experiences.size()}, {"scripts", panel.scripts.size()}, {"source", personas.source},
                        {"experienceSource", personas.experienceSource}, {"version", personas.version}, {"note", personas.note}};
    const auto& llm = elicitor.stats();
    json["llm"] = {{"model", llm.reportedModel.empty() ? llm.requestedModel : llm.reportedModel}, {"requestedModel", llm.requestedModel},
                   {"calls", llm.calls}, {"costUsd", llm.costKnown ? Json(llm.costUsd) : Json(nullptr)}};
    Json readings = Json::array();
    for (const auto& c : candidates) readings.push_back({{"id", c.id}, {"card", to_json(c.card)}, {"reading", to_json(c.reading)}});
    const Json input{{"engineVersion", ENGAGEMENT_VERSION}, {"seed", std::to_string(deps.options.seed)}, {"readings", readings}};
    update_survey(row.id, {.status = "done", .input = input, .result = json, .error = ""}, {"running"}, SurveyKind::engagement);
}

} // namespace

void run_engagement_job(const std::string& id, const EngagementDeps& deps) {
    std::string problem;
    try {
        if (const auto row = get_survey(id, SurveyKind::engagement)) run(*row, deps);
        return;
    } catch (const std::exception& e) {
        problem = e.what();
    }
    log::warn("[engagement] " + id + ": " + problem);
    try {
        update_survey(id, {.status = "failed", .error = problem}, {}, SurveyKind::engagement);
    } catch (const std::exception& e) {
        log::error("[engagement] 失敗の記録もできません: " + std::string(e.what()));
    }
}

} // namespace di::opinion_survey
