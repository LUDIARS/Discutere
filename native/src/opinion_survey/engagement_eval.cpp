#include "opinion_survey/engagement_eval.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "base/fsutil.hpp"
#include "base/json.hpp"

namespace di::opinion_survey {
namespace {

double bounded(const Json& object, std::string_view key, double lo, double hi) {
    const auto value = json_opt_number(object, key);
    if (!value || !std::isfinite(*value) || *value < lo - 1e-9 || *value > hi + 1e-9) throw std::runtime_error("Histrio の評価の値が不正です");
    return std::clamp(*value, lo, hi);
}

PersonaOpinion read_opinion(const Json& raw) {
    PersonaOpinion out;
    out.undetermined = json_bool(raw, "undetermined");
    if (out.undetermined) return out;
    out.position = bounded(raw, "position", -1, 1);
    out.refusal = bounded(raw, "refusal", 0, 1);
    out.conflict = bounded(raw, "conflict", 0, 1);
    out.stake = bounded(raw, "stake", 0, 1);
    for (const auto& reason : json_array(raw, "reasons")) {
        const auto effect = json_string(reason, "effect");
        if (effect != "helps" && effect != "harms") throw std::runtime_error("Histrio の評価の理由が不正です");
        out.reasons.push_back({json_string(reason, "concern"), effect == "helps" ? 1 : -1, bounded(reason, "pull", 0, 1e6), json_bool(reason, "refused")});
    }
    return out;
}

Json claims_json(const std::vector<Claim>& claims) {
    Json out = Json::array();
    for (const auto& claim : claims) {
        Json item{{"concern", claim.concern}, {"direction", claim.direction > 0 ? "helps" : "harms"}, {"strength", claim.strength}};
        if (claim.severity != Severity::ordinary) item["severity"] = severity_id(claim.severity);
        out.push_back(std::move(item));
    }
    return out;
}

} // namespace

std::map<std::string, std::string> load_persona_seeds(const std::string& repo_root) {
    const auto path = fs::join(repo_root, "data/opinion-survey/persona-templates.json");
    const auto text = fs::read_file(path, 1u << 18);
    if (!text) throw std::runtime_error("読めません: " + path);
    const auto document = parse_json_or_throw(*text);
    std::map<std::string, std::string> out;
    for (const auto& entry : json_array(document, "templates")) out.emplace(json_string(entry, "id"), json_string(entry, "histrio_seed"));
    return out;
}

EvaluateFn histrio_evaluator(integrations::HistrioClient client, std::vector<PersonaTrait> personas, std::map<std::string, std::string> seeds,
                             std::string expected_catalog, std::shared_ptr<EvaluateStats> stats) {
    return [client = std::move(client), personas = std::move(personas), seeds = std::move(seeds), expected_catalog = std::move(expected_catalog),
            stats = std::move(stats)](const std::vector<std::size_t>& chosen, const std::vector<std::vector<Claim>>& items) {
        std::vector<std::vector<PersonaOpinion>> out(chosen.size(), std::vector<PersonaOpinion>(items.size()));
        for (std::size_t p0 = 0; p0 < chosen.size(); p0 += EVALUATE_MAX_PERSONAS) {
            const auto people = std::min(EVALUATE_MAX_PERSONAS, chosen.size() - p0);
            const auto width = std::min(EVALUATE_MAX_ITEMS, EVALUATE_MAX_PAIRS / people);
            for (std::size_t i0 = 0; i0 < items.size(); i0 += width) {
                const auto count = std::min(width, items.size() - i0);
                Json request{{"personas", Json::array()}, {"items", Json::array()}};
                for (std::size_t p = 0; p < people; ++p) {
                    const auto& id = personas.at(chosen[p0 + p]).id;
                    const auto seed = seeds.find(id);
                    if (seed == seeds.end() || seed->second.empty()) throw std::runtime_error("経験の型の seed がありません: " + id);
                    request["personas"].push_back({{"key", id}, {"standpoint", "player"}, {"seed", seed->second}});
                }
                for (std::size_t i = 0; i < count; ++i)
                    request["items"].push_back({{"key", "i" + std::to_string(i0 + i)}, {"claims", claims_json(items[i0 + i])}});
                const auto reply = client.evaluate(request);
                if (!reply.value) throw std::runtime_error("Histrio の評価: " + (reply.error.empty() ? "未設定" : reply.error));
                if (json_string(json_object(*reply.value, "catalogs"), "player") != expected_catalog)
                    throw std::runtime_error("Histrio の評価: 遊び手の関心の版が写しと違います");
                const auto& rows = json_array(*reply.value, "results");
                if (rows.size() != people) throw std::runtime_error("Histrio の評価: 答えの数が合いません");
                for (std::size_t p = 0; p < people; ++p) {
                    if (!rows[p].is_array() || rows[p].size() != count) throw std::runtime_error("Histrio の評価: 答えの数が合いません");
                    for (std::size_t i = 0; i < count; ++i) out[p0 + p][i0 + i] = read_opinion(rows[p][i]);
                }
                if (stats) {
                    ++stats->requests;
                    stats->pairs += people * count;
                }
            }
        }
        return out;
    };
}

} // namespace di::opinion_survey
