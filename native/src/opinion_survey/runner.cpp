#include "opinion_survey/runner.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>

#include "base/log.hpp"
#include "base/strings.hpp"
#include "flow/tags.hpp"
#include "opinion_survey/analysis.hpp"
#include "opinion_survey/plan_json.hpp"
#include "opinion_survey/respondent_axes.hpp"
#include "opinion_survey/store.hpp"

namespace di::opinion_survey {
namespace {

constexpr std::size_t kMaxPastedVoices = 200;

std::vector<std::string> strings(const Json& object, std::string_view key, std::size_t max_items, std::int64_t max_chars) {
    std::vector<std::string> out;
    for (const auto& item : json_array(object, key)) {
        if (!item.is_string()) continue;
        auto value = str::js_slice(str::trim(item.get<std::string>()), 0, max_chars);
        if (value.empty()) continue;
        if (out.size() >= max_items) throw std::runtime_error("「" + std::string(key) + "」は " + std::to_string(max_items) + " 件までです");
        out.push_back(std::move(value));
    }
    return out;
}

SurveyRequest to_request(const Json& json) {
    return {json_string(json, "topic"), json_string(json, "gameTitle"), json_string(json, "statusQuo"),
            strings(json, "policies", 5, 200), strings(json, "axes", 5, 200)};
}

Json personas_to_json(const std::vector<PersonaTrait>& personas) {
    Json out = Json::array();
    for (const auto& p : personas) {
        Json concerns = Json::array();
        for (const auto& c : p.concerns) concerns.push_back({{"id", c.id}, {"seek", c.seek}, {"guard", c.guard}});
        out.push_back({{"id", p.id}, {"label", p.label}, {"source", p.source}, {"version", p.version}, {"shift", p.shift},
                       {"concerns", concerns}});
    }
    return out;
}

Json options_to_json(const SurveyOptions& o) {
    return Json{{"seed", std::to_string(o.seed)}, {"respondents", o.respondents}, {"replications", o.replications},
                {"replicationRespondents", o.replicationRespondents}, {"randomProfiles", o.randomProfiles},
                {"perturbation", o.perturbation}};
}

template <class Fn>
void guarded(const std::string& id, Fn&& fn) {
    std::string problem;
    try {
        fn();
        return;
    } catch (const std::exception& e) {
        problem = e.what();
    } catch (...) {
        problem = "不明な失敗";
    }
    log::warn("[opinion-survey] " + id + ": " + problem);
    try {
        update_survey(id, {.status = "failed", .error = problem});
    } catch (const std::exception& e) {
        log::error("[opinion-survey] 失敗の記録もできません: " + std::string(e.what()));
    }
}

/** 割合 (shares) は、あとで実際の数字と照らすために残す。報告と画面は言葉だけを読む。 */
Json direct_json(const Plan& plan, const DirectAnswer& direct) {
    Json policies = Json::array();
    for (std::size_t p = 0; p < direct.policies.size(); ++p) {
        const auto& split = direct.policies[p];
        policies.push_back({{"id", plan.policies[p].id},
                            {"lean", lean_id(split.range.lean)},
                            {"leanLabel", lean_label(split.range.lean)},
                            {"oppositePossible", split.range.oppositePossible},
                            {"rangeLabel", lean_range_label(split.range)},
                            {"shares", split.shares}});
    }
    return Json{{"leanAt", LEAN_AT},
                {"halfWidth", LEAN_HALF_WIDTH},
                {"rankCorrelation", direct.rankCorrelation ? Json(*direct.rankCorrelation) : Json(nullptr)},
                {"policies", policies}};
}

/**
 * 割合 (share) は残すだけで、報告と画面は言葉 (shareLabel) を読む。
 * direct があれば、2 通りの聞き方 (割れ方を直接 / 反応を書かせて数える) で向きが逆になった施策に印を付ける。
 */
Json reactions_json(const Plan& plan, const std::vector<PolicyReactions>& reactions, const std::optional<DirectAnswer>& direct) {
    Json policies = Json::array();
    for (std::size_t p = 0; p < reactions.size(); ++p) {
        const auto& s = reactions[p].summary;
        Json items = Json::array();
        for (const auto& r : reactions[p].items)
            items.push_back({{"text", r.text}, {"who", r.who}, {"about", r.about}, {"stance", r.stance},
                             {"stanceLabel", stance_label(r.stance)}, {"share", r.share}, {"shareLabel", share_word(r.share)},
                             {"loud", loudness_id(r.loud)}, {"loudLabel", loudness_label(r.loud)},
                             {"act", act_id(r.act)}, {"actLabel", act_label(r.act)},
                             {"read", view_id(r.read)}, {"readLabel", view_label(r.read)}});
        const auto asked = direct ? direct->policies[p].range.lean : Lean::unclear;
        const bool conflict = direct && asked != Lean::unclear && s.lean != Lean::unclear && asked != s.lean;
        policies.push_back({{"id", plan.policies[p].id},
                            {"items", items},
                            {"shares", s.shares},
                            {"lean", lean_id(s.lean)},
                            {"leanLabel", lean_label(s.lean)},
                            {"loudLean", s.loudLean ? Json(lean_id(*s.loudLean)) : Json(nullptr)},
                            {"loudLeanLabel", s.loudLean ? Json(lean_label(*s.loudLean)) : Json(nullptr)},
                            {"silentShare", s.silentShare},
                            {"silentLabel", share_word(s.silentShare)},
                            {"loudShare", s.loudShare},
                            {"againstButUse", s.againstButUse},
                            {"supportButIdle", s.supportButIdle},
                            {"readShares", {{"none", s.readShares[0]}, {"glance", s.readShares[1]}, {"full", s.readShares[2]}}},
                            {"unreadLabel", share_word(s.readShares[0])},
                            {"fullLean", s.fullLean ? Json(lean_id(*s.fullLean)) : Json(nullptr)},
                            {"fullLeanLabel", s.fullLean ? Json(lean_label(*s.fullLean)) : Json(nullptr)},
                            {"conflictsWithDirect", conflict}});
    }
    return Json{{"policies", policies}};
}

Json writing_json(const Plan& plan, const Writing& writing, const SurveyResult& result) {
    Json opinions = Json::array(), proposals = Json::array();
    for (const auto& o : writing.opinions) {
        const auto& person = result.panel[static_cast<std::size_t>(o.respondent)];
        opinions.push_back({{"respondent", o.respondent}, {"segment", plan.segments[person.segment].label},
                            {"policy", plan.policies[o.policy].label}, {"side", o.side}, {"text", o.text}});
    }
    for (const auto& p : writing.proposals) proposals.push_back({{"title", p.title}, {"body", p.body}});
    return Json{{"opinions", opinions}, {"proposals", proposals}};
}

} // namespace

Json normalize_request(const Json& body) {
    if (!body.is_object()) throw std::runtime_error("JSON オブジェクトを送ってください");
    const auto topic = str::js_slice(str::trim(json_string(body, "topic")), 0, 400);
    if (topic.empty()) throw std::runtime_error("議題を入力してください");
    Json out{{"topic", topic},
             {"gameTitle", str::js_slice(str::trim(json_string(body, "gameTitle")), 0, 100)},
             {"statusQuo", str::js_slice(str::trim(json_string(body, "statusQuo")), 0, 2000)}};
    out["policies"] = strings(body, "policies", 5, 200);
    out["axes"] = strings(body, "axes", 5, 200);
    out["tags"] = strings(body, "tags", 10, 20);
    out["voices"] = strings(body, "voices", kMaxPastedVoices, 1000);
    out["autoRun"] = json_bool(body, "autoRun");
    return out;
}

std::vector<std::string> collect_voices(const Json& request, const SurveyDeps& deps) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    const auto add = [&](const std::string& raw) {
        auto text = str::js_slice(str::trim(str::collapse_whitespace(raw)), 0, 1000);
        if (text.empty() || str::to_lower_ascii(text).starts_with("[synthetic]")) return;
        if (seen.insert(text).second) out.push_back(std::move(text));
    };
    for (const auto& voice : strings(request, "voices", kMaxPastedVoices, 1000)) add(voice);
    if (deps.listExternalVoices && flow::can_collect_external(strings(request, "tags", 10, 20)) && std::ssize(out) < deps.maxVoices) {
        const auto game = json_string(request, "gameTitle");
        const std::vector<std::string> terms{game.empty() ? json_string(request, "topic") : game};
        // 貼り付けた感想は (上限 200 件まで) すべて使い、残りの枠だけを声の置き場から埋める。
        for (const auto& voice : deps.listExternalVoices(terms, deps.maxVoices))
            if (std::ssize(out) < deps.maxVoices) add(voice.content);
    }
    return out;
}

void plan_survey(const std::string& id, const SurveyDeps& deps) {
    guarded(id, [&] {
        const auto row = get_survey(id);
        if (!row) return;
        if (!deps.llm) throw std::runtime_error("LLM が設定されていません");
        if (!deps.loadConcerns) throw std::runtime_error("関心の一覧が設定されていません");
        Elicitor elicitor(*deps.llm, deps.model);
        const auto plan = elicitor.fill_rules(elicitor.design(to_request(row->request), deps.loadConcerns()));
        update_survey(id, {.status = "planned", .plan = to_json(plan), .error = ""}, {"planning"});
    });
}

void run_survey_job(const std::string& id, const SurveyDeps& deps) {
    guarded(id, [&] {
        const auto row = get_survey(id);
        if (!row) return;
        if (!deps.llm) throw std::runtime_error("LLM が設定されていません");
        Elicitor elicitor(*deps.llm, deps.model);
        SurveyInput in;
        in.options = deps.options;
        in.plan = plan_from_json(row->plan);
        in.plan.topic = row->topic;
        // 軸か層を直したあとの案には経験則表が無いので、聞き直す。
        if (in.plan.rules.empty()) in.plan = elicitor.fill_rules(std::move(in.plan));

        const auto personas = deps.loadPersonas ? deps.loadPersonas() : PersonaLoad{};
        in.personas = personas.traits;
        const auto voices = collect_voices(row->request, deps);
        if (!voices.empty())
            for (const auto& tag : elicitor.tag_voices(in.plan, voices))
                (is_holdout_voice(voices[tag.voiceIndex]) ? in.holdout : in.material).push_back(tag);

        const auto result = analyze_survey(in);
        Json json = result_to_json(result);
        json["seed"] = std::to_string(in.options.seed);
        json["personas"] = {{"count", in.personas.size()}, {"source", personas.source}, {"version", personas.version},
                            {"experienceSource", personas.experienceSource}, {"experienceVersion", personas.experienceVersion}, {"note", personas.note}};
        Json notes = Json::array();
        // 割れ方と文章は、できなくても分析の結果は残す。できなかったことは結果に書き、計算の賛成率では代えない (DI-OS-12)。
        std::optional<DirectAnswer> direct;
        json["direct"] = nullptr;
        try {
            direct = elicitor.ask_split(to_request(row->request), result);
            json["direct"] = direct_json(result.blended, *direct);
        } catch (const std::exception& e) {
            notes.push_back(std::string("賛否の向きは出せていません: ") + e.what());
        }
        json["writing"] = {{"opinions", Json::array()}, {"proposals", Json::array()}};
        try {
            json["writing"] = writing_json(result.blended, elicitor.write(result, direct), result);
        } catch (const std::exception& e) {
            notes.push_back(std::string("意見と提案の文章はできていません: ") + e.what());
        }
        // 最後に聞く。呼び出しの上限に当たっても、割れ方と文章は先に済んでいる。
        json["reactions"] = nullptr;
        try {
            std::vector<std::string> samples;
            for (const auto& voice : voices)
                if (!is_holdout_voice(voice)) samples.push_back(voice);
            json["reactions"] = reactions_json(result.blended, elicitor.ask_reactions(to_request(row->request), result.blended, samples), direct);
        } catch (const std::exception& e) {
            notes.push_back(std::string("出そうな反応は書けていません: ") + e.what());
        }
        json["notes"] = notes;
        json["llm"] = {{"model", elicitor.stats().reportedModel.empty() ? elicitor.stats().requestedModel : elicitor.stats().reportedModel},
                       {"requestedModel", elicitor.stats().requestedModel},
                       {"calls", elicitor.stats().calls},
                       {"costUsd", elicitor.stats().costKnown ? Json(elicitor.stats().costUsd) : Json(nullptr)}};

        Json input{{"engineVersion", ENGINE_VERSION},
                   {"plan", to_json(in.plan)},
                   {"material", tags_to_json(in.material)},
                   {"holdout", tags_to_json(in.holdout)},
                   {"personas", personas_to_json(in.personas)},
                   {"options", options_to_json(in.options)}};
        update_survey(id, {.status = "done", .plan = to_json(in.plan), .input = input, .result = json, .error = ""}, {"running"});
    });
}

SurveyResult replay_survey(const Json& input) {
    if (json_string(input, "engineVersion") != ENGINE_VERSION)
        throw std::runtime_error("計算の版が変わったので、同じ行列を作り直せません。分析をやり直してください");
    SurveyInput in;
    in.plan = plan_from_json(json_object(input, "plan"));
    in.material = tags_from_json(json_array(input, "material"), in.plan.axes.size());
    in.holdout = tags_from_json(json_array(input, "holdout"), in.plan.axes.size());
    for (const auto& raw : json_array(input, "personas")) {
        PersonaTrait trait{json_string(raw, "id"), json_string(raw, "label"), json_string(raw, "source"), json_string(raw, "version"), {}, {}};
        for (const auto& v : json_array(raw, "shift")) trait.shift.push_back(v.is_number() ? v.get<double>() : 0.0);
        for (const auto& c : json_array(raw, "concerns"))
            trait.concerns.push_back({json_string(c, "id"), json_number(c, "seek"), json_number(c, "guard")});
        in.personas.push_back(std::move(trait));
    }
    const auto& o = json_object(input, "options");
    in.options.seed = std::stoull(json_string(o, "seed", "0"));
    in.options.respondents = static_cast<int>(json_int(o, "respondents"));
    in.options.replications = static_cast<int>(json_int(o, "replications"));
    in.options.replicationRespondents = static_cast<int>(json_int(o, "replicationRespondents"));
    in.options.randomProfiles = static_cast<int>(json_int(o, "randomProfiles"));
    in.options.perturbation = json_number(o, "perturbation");
    return analyze_survey(in);
}

} // namespace di::opinion_survey
