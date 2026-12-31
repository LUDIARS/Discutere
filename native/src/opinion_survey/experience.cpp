#include "opinion_survey/experience.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <utility>

namespace di::opinion_survey {
namespace {

// Histrio data/concerns-player.json の tuning。
constexpr double kGain = 1.8, kFeedback = 0.9;
constexpr std::size_t kMaxReasons = 2;

struct Argument {
    double care = 0;
    double evidence = 0;
    double acceptance = 0.5;
    double weight() const { return care * evidence; }
};
/** (関心, 向き) → 論点。Histrio と同じ並び (同点の理由の順が変わらないように)。 */
using Arguments = std::map<std::pair<std::string, int>, Argument>;
using Refusals = std::map<std::pair<std::string, std::string_view>, double>;

const PersonaConcern& concern_of(const PersonaTrait& persona, const std::string& id) {
    const auto it = std::ranges::find(persona.concerns, id, &PersonaConcern::id);
    if (it == persona.concerns.end()) throw std::invalid_argument("人格に無い関心です: " + id);
    return *it;
}

double piled(double evidence, double strength) { return 1 - (1 - evidence) * (1 - strength); }

void hear(Arguments& arguments, const PersonaTrait& persona, const Claim& claim) {
    const auto& concern = concern_of(persona, claim.concern);
    auto& argument =
        arguments.try_emplace({claim.concern, claim.direction}, Argument{claim.direction > 0 ? concern.seek : concern.guard}).first->second;
    argument.evidence = piled(argument.evidence, claim.strength);
}

/** 論点の採否と賛否を、互いに合うところまで動かす。 */
double settle(Arguments& arguments, double rigidity) {
    const double feedback = kFeedback * (0.5 + 0.5 * rigidity);
    double position = 0;
    // Histrio の式にある「前の自分の意見へのこだわり」は、1 件を最初から聞くだけなら 0 なので書かない。
    for (int step = 0; step < 256; ++step) {
        double drive = 0;
        for (auto& [key, argument] : arguments) {
            argument.acceptance = std::clamp(0.5 + 0.5 * feedback * key.second * position, 0.0, 1.0);
            drive += key.second * argument.weight() * argument.acceptance;
        }
        const double next = position + 0.5 * (std::tanh(kGain * drive) - position);
        const bool settled = std::abs(next - position) < 1e-12;
        position = next;
        if (settled) break;
    }
    return position;
}

} // namespace

std::string_view severity_id(Severity severity) {
    switch (severity) {
    case Severity::exclusion: return "exclusion";
    case Severity::uncontrollable: return "uncontrollable";
    case Severity::betrayal: return "betrayal";
    case Severity::ordinary: break;
    }
    return "ordinary";
}

std::optional<Severity> severity_from(std::string_view id) {
    for (const auto severity : {Severity::ordinary, Severity::exclusion, Severity::uncontrollable, Severity::betrayal})
        if (severity_id(severity) == id) return severity;
    return std::nullopt;
}

PersonaOpinion form_opinion(const PersonaTrait& persona, const std::vector<Claim>& claims) {
    PersonaOpinion out;
    out.undetermined = claims.empty();
    if (out.undetermined) return out;
    Arguments weighed, lenient;
    Refusals refusals;
    for (const auto& claim : claims) {
        hear(lenient, persona, claim);
        if (claim.severity == Severity::ordinary) {
            hear(weighed, persona, claim);
        } else {
            auto& evidence = refusals[{claim.concern, severity_id(claim.severity)}];
            evidence = piled(evidence, claim.strength);
        }
    }
    const double plain = settle(weighed, persona.rigidity);
    out.position = plain;
    const auto wariness = [&](const std::string& id) {
        const auto& concern = concern_of(persona, id);
        return std::max(concern.guard, concern.scar);
    };
    if (!refusals.empty()) {
        double accepted = 1;
        for (const auto& [key, evidence] : refusals) accepted *= 1 - wariness(key.first) * evidence;
        out.refusal = 1 - accepted;
        out.position = std::min(settle(lenient, persona.rigidity), accepted * plain - out.refusal);
    }

    double helps = 0, harms = 0, untouched = 1;
    for (const auto& [key, argument] : weighed) {
        const double pull = argument.weight() * argument.acceptance;
        (key.second > 0 ? helps : harms) += pull;
        untouched *= 1 - argument.weight();
        out.reasons.push_back({key.first, key.second, pull, false});
    }
    for (const auto& [key, evidence] : refusals) {
        const double weight = wariness(key.first) * evidence;
        harms += weight;
        untouched *= 1 - weight;
        out.reasons.push_back({key.first, -1, weight, true});
    }
    std::ranges::stable_sort(out.reasons, std::ranges::greater{}, &OpinionReason::pull);
    if (out.reasons.size() > kMaxReasons) out.reasons.resize(kMaxReasons);
    out.conflict = helps + harms > 0 ? 2 * std::min(helps, harms) / (helps + harms) : 0;
    out.stake = 1 - untouched;
    return out;
}

std::vector<Claim> merge_claims(const std::vector<Claim>& claims) {
    std::vector<Claim> out;
    for (const auto& claim : claims) {
        const auto it = std::ranges::find_if(out, [&](const Claim& known) {
            return known.concern == claim.concern && known.direction == claim.direction && known.severity == claim.severity;
        });
        if (it == out.end()) out.push_back(claim);
        else it->strength = piled(it->strength, claim.strength);
    }
    if (out.size() > EVALUATE_MAX_CLAIMS) {
        // ほかの良い点と足し引きしない損は、弱くても落とさない。
        std::ranges::stable_sort(out, [](const Claim& a, const Claim& b) {
            const bool sa = a.severity != Severity::ordinary, sb = b.severity != Severity::ordinary;
            return sa != sb ? sa : a.strength > b.strength;
        });
        out.resize(EVALUATE_MAX_CLAIMS);
    }
    return out;
}

EvaluateFn local_evaluator(std::vector<PersonaTrait> personas) {
    return [personas = std::move(personas)](const std::vector<std::size_t>& chosen, const std::vector<std::vector<Claim>>& items) {
        std::vector<std::vector<PersonaOpinion>> out;
        out.reserve(chosen.size());
        for (const auto persona : chosen) {
            auto& row = out.emplace_back();
            row.reserve(items.size());
            for (const auto& claims : items) row.push_back(form_opinion(personas.at(persona), claims));
        }
        return out;
    };
}

} // namespace di::opinion_survey
