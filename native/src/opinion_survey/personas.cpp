#include "opinion_survey/personas.hpp"

#include <algorithm>
#include <stdexcept>

#include "base/fsutil.hpp"
#include "opinion_survey/respondent_axes.hpp"

namespace di::opinion_survey {
namespace {

using Stance = std::array<double, 5>;
enum StanceAxis : std::size_t { kSupport, kAct, kEngage, kCertainty, kFocus };

/** 主ドライバーの出方 (RESPONDENT_AXES の順: 新しさ, 周囲, 愛着, 熱量, 求めるもの, 体験)。 */
std::array<double, RESPONDENT_AXES.size()> driver_shift(const std::string& driver) {
    if (driver == "perfect") return {-0.1, 0, 0, 0.1, 0.3, 0};
    if (driver == "please") return {0, 0.3, 0, 0, -0.2, 0};
    if (driver == "try-hard" || driver == "try") return {0.2, 0, 0, 0.1, 0.1, 0};
    if (driver == "be-strong" || driver == "strong") return {0, -0.3, 0.1, 0, 0.1, 0};
    if (driver == "hurry") return {0.2, 0, -0.1, 0, 0, 0};
    return {};
}

Stance reaction_of(const PersonaPattern& pattern, std::string_view feature) {
    const auto it = std::ranges::find(pattern.reactions, feature, &std::pair<std::string, Stance>::first);
    return it == pattern.reactions.end() ? Stance{} : it->second;
}

constexpr const char* kExperienceCopy = "data/opinion-survey/histrio-experience.json";

Json read_data(const std::string& repo_root, const char* name) {
    const auto path = fs::join(repo_root, name);
    const auto text = fs::read_file(path, 1u << 18);
    if (!text) throw std::runtime_error("読めません: " + path);
    return parse_json_or_throw(*text);
}

/** 型は母集団の標本ではない。平均の偏りはセグメントが持ち、人格は人ごとの差だけを足す。 */
void center(std::vector<PersonaTrait>& traits) {
    for (std::size_t axis = 0; axis < RESPONDENT_AXES.size() && !traits.empty(); ++axis) {
        double sum = 0;
        for (const auto& trait : traits) sum += trait.shift[axis];
        for (auto& trait : traits)
            trait.shift[axis] = std::clamp(trait.shift[axis] - sum / static_cast<double>(traits.size()), -1.0, 1.0);
    }
}

} // namespace

std::vector<PersonaTrait> to_traits(const std::vector<PersonaTemplate>& templates, const std::vector<PersonaPattern>& patterns,
                                    const std::string& source) {
    std::vector<PersonaTrait> out;
    for (const auto& item : templates) {
        const auto it = std::ranges::find(patterns, item.patternId, &PersonaPattern::id);
        if (it == patterns.end()) continue;
        // アンケートの問いは「新しい案をどう思うか」なので、新規提案・前例・条件・リスクへの反応を見る。
        const auto proposal = reaction_of(*it, "proposal");
        const auto precedent = reaction_of(*it, "precedent");
        const auto condition = reaction_of(*it, "condition");
        const auto risk = reaction_of(*it, "risk");
        const auto success = reaction_of(*it, "success");
        const auto driver = driver_shift(item.driver);
        PersonaTrait trait{item.id, item.name, source, it->version, std::vector<double>(driver.begin(), driver.end()), {}};
        trait.shift[0] += 0.8 * proposal[kSupport] + 0.8 * proposal[kAct] + 0.4 * proposal[kEngage] + 0.4 * condition[kAct];
        trait.shift[1] += 0.6 * precedent[kCertainty] + 0.6 * it->base[kFocus];
        trait.shift[2] += -0.8 * proposal[kSupport] + 0.6 * precedent[kSupport];
        trait.shift[3] += 0.5 * (risk[kEngage] + success[kEngage]);
        out.push_back(std::move(trait));
    }
    center(out);
    return out;
}

std::vector<PersonaTrait> experience_traits(const std::vector<ExperiencePersona>& personas, const std::string& source) {
    std::vector<PersonaTrait> out;
    for (const auto& persona : personas) {
        const auto care = [&](std::string_view id, double PersonaConcern::* side) {
            const auto it = std::ranges::find(persona.concerns, id, &PersonaConcern::id);
            return it == persona.concerns.end() ? 0.0 : (*it).*side;
        };
        PersonaTrait trait{persona.id, persona.name, source, persona.version, std::vector<double>(RESPONDENT_AXES.size(), 0.0),
                           persona.concerns, persona.rigidity};
        trait.shift[0] = care("novelty", &PersonaConcern::seek) - care("continuity", &PersonaConcern::guard);
        trait.shift[1] = -persona.rigidity;  // 考えの固い人格ほど、周りに合わせない。
        trait.shift[2] = care("continuity", &PersonaConcern::seek) + care("continuity", &PersonaConcern::guard) - care("novelty", &PersonaConcern::seek);
        out.push_back(std::move(trait));
    }
    center(out);
    return out;
}

std::vector<ExperiencePersona> parse_bundled_experience(const Json& document) {
    std::vector<ExperiencePersona> out;
    for (const auto& entry : json_array(document, "personas")) {
        ExperiencePersona persona{json_string(entry, "id"), json_string(entry, "name"), json_string(document, "version"), {},
                                  json_number(entry, "rigidity")};
        for (const auto& c : json_array(entry, "concerns"))
            persona.concerns.push_back({json_string(c, "id"), json_number(c, "seek"), json_number(c, "guard"), json_number(c, "scar")});
        if (!persona.id.empty() && !persona.concerns.empty()) out.push_back(std::move(persona));
    }
    return out;
}

std::vector<PersonaTemplate> parse_templates(const Json& document) {
    std::vector<PersonaTemplate> out;
    for (const auto& entry : json_array(document, "templates")) {
        PersonaTemplate item{json_string(entry, "id"), json_string(entry, "name"), json_string(entry, "script_pattern"),
                             json_string(entry, "driver")};
        if (!item.id.empty() && !item.patternId.empty() && out.size() < 256) out.push_back(std::move(item));
    }
    return out;
}

std::vector<PersonaPattern> parse_bundled_patterns(const Json& document) {
    const auto version = json_string(document, "version");
    const auto vector = [](const Json& raw) {
        Stance out{};
        if (!raw.is_array() || raw.size() != out.size()) throw std::runtime_error("人格の写しの形が不正です");
        for (std::size_t i = 0; i < out.size(); ++i) out[i] = std::clamp(raw[i].get<double>(), -1.0, 1.0);
        return out;
    };
    std::vector<PersonaPattern> out;
    for (const auto& entry : json_array(document, "patterns")) {
        PersonaPattern pattern{json_string(entry, "id"), version, vector(entry.at("base")), {}};
        for (const auto& [feature, raw] : json_object(entry, "reactions").items()) pattern.reactions.emplace_back(feature, vector(raw));
        out.push_back(std::move(pattern));
    }
    return out;
}

std::vector<ConcernInfo> parse_concerns(const Json& document) {
    if (json_string(document, "standpoint") != "player") throw std::runtime_error("経験エンジンの写しが遊び手のものではありません");
    std::vector<ConcernInfo> out;
    for (const auto& entry : json_array(document, "concerns")) {
        ConcernInfo concern{json_string(entry, "id"), json_string(entry, "label"), json_string(entry, "meaning")};
        const bool repeated = std::ranges::find(out, concern.id, &ConcernInfo::id) != out.end();
        if (concern.id.empty() || concern.label.empty() || concern.meaning.empty() || repeated)
            throw std::runtime_error("関心の一覧の形が不正です");
        out.push_back(std::move(concern));
    }
    if (out.empty()) throw std::runtime_error("関心の一覧がありません");
    return out;
}

std::vector<ConcernInfo> load_concerns(const std::string& repo_root) { return parse_concerns(read_data(repo_root, kExperienceCopy)); }

PersonaLoad load_personas(const integrations::HistrioClient& histrio, const std::string& repo_root) {
    const auto read = [&](const char* name) { return read_data(repo_root, name); };
    PersonaLoad out;
    const auto note = [&](const std::string& text) { out.note += (out.note.empty() ? "" : " / ") + text; };
    if (!histrio.enabled()) note("HISTRIO_URL が未設定");

    const auto templates = parse_templates(read("data/debater-templates.json"));
    if (histrio.enabled()) {
        const auto reply = histrio.script_patterns();
        std::vector<PersonaPattern> patterns;
        if (reply.value) {
            for (const auto& p : *reply.value)
                if (p.base) patterns.push_back({p.id, p.version, *p.base, p.reactions});
        } else {
            note("Histrio の脚本: " + reply.error);
        }
        out.traits = to_traits(templates, patterns, "histrio");
        if (out.traits.size() == templates.size()) out.source = "histrio";
        else if (reply.value) note("Histrio の脚本に反応表がありません");
    }
    if (out.source.empty()) {
        out.traits = to_traits(templates, parse_bundled_patterns(read("data/opinion-survey/histrio-patterns.json")), "bundled");
        out.source = "bundled";
    }
    if (out.traits.empty()) throw std::runtime_error("使える人格がありません");
    out.version = out.traits.front().version;

    const auto copy = read(kExperienceCopy);
    const auto known = parse_concerns(copy);
    std::vector<ExperiencePersona> lived;
    const auto survey_templates = read("data/opinion-survey/persona-templates.json");
    const auto& entries = json_array(survey_templates, "templates");
    if (histrio.enabled()) {
        for (const auto& entry : entries) {
            const auto id = json_string(entry, "id");
            const auto reply = histrio.profile(id);
            // 指示文は写しの関心の一覧から作る。作り手のまま登録された型や、関心の並びが違う版は、関心が届かないので使わない。
            const bool same = reply.value && std::ranges::equal(reply.value->concerns, known, {}, &integrations::HistrioConcern::id, &ConcernInfo::id);
            if (!same) {
                // 1 体でも欠けたら、版の違う人格を混ぜないよう全員を写しにする。
                note("Histrio の経験エンジンの型 " + id + ": " + (reply.value ? "遊び手の関心の一覧と合いません" : reply.error));
                lived.clear();
                break;
            }
            ExperiencePersona persona{id, json_string(entry, "name"), reply.value->concernVersion, {}, reply.value->rigidity};
            for (const auto& c : reply.value->concerns) persona.concerns.push_back({c.id, c.seek, c.guard, c.scar});
            lived.push_back(std::move(persona));
        }
    }
    out.experienceSource = lived.empty() ? "bundled" : "histrio";
    if (lived.empty()) lived = parse_bundled_experience(copy);
    if (lived.empty()) throw std::runtime_error("経験エンジンの人格がありません");
    out.experienceVersion = lived.front().version;
    for (auto& trait : experience_traits(lived, out.experienceSource)) out.traits.push_back(std::move(trait));
    return out;
}

} // namespace di::opinion_survey
