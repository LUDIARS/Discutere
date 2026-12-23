#pragma once
// Histrio の擬似人格を、答える人の軸の癖に写す (spec §3.2)。
//
// 使うのは Histrio で定義する型だけで、2 種類ある。
//   経験エンジンの型   data/opinion-survey/persona-templates.json の tpl-survey-*。関心の強さが施策の軸の好みに効く
//   人生脚本の型       data/debater-templates.json の tpl-*。反応の癖が答える人の軸に効く
// 回答者 1 人ずつを Histrio の人格として登録しない (Histrio README「使い捨ての議論者は登録しない」)。
// Histrio につながらないときは、版を固定した写し (data/opinion-survey/histrio-*.json) を使う。
#include <array>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "base/json.hpp"
#include "integrations/histrio_client.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

struct PersonaTemplate {
    std::string id;
    std::string name;
    std::string patternId;
    std::string driver;
};

struct PersonaPattern {
    std::string id;
    std::string version;
    std::array<double, 5> base{};
    std::vector<std::pair<std::string, std::array<double, 5>>> reactions;
};

/** 立場 5 軸の反応 → 答える人の軸。人格どうしの差だけを残す (全員の平均は 0 に揃える)。 */
std::vector<PersonaTrait> to_traits(const std::vector<PersonaTemplate>& templates, const std::vector<PersonaPattern>& patterns,
                                    const std::string& source);

std::vector<PersonaTemplate> parse_templates(const Json& document);
std::vector<PersonaPattern> parse_bundled_patterns(const Json& document);

/** 経験エンジンの人格 1 体 (Histrio の profile か写しから)。 */
struct ExperiencePersona {
    std::string id;
    std::string name;
    std::string version;
    std::vector<PersonaConcern> concerns;
    double rigidity = 0;
};
std::vector<PersonaTrait> experience_traits(const std::vector<ExperiencePersona>& personas, const std::string& source);
std::vector<ExperiencePersona> parse_bundled_experience(const Json& document);
/** 写しにある遊び手の関心の一覧。遊び手の写しでなければ std::runtime_error。 */
std::vector<ConcernInfo> parse_concerns(const Json& document);
std::vector<ConcernInfo> load_concerns(const std::string& repo_root);

struct PersonaLoad {
    std::vector<PersonaTrait> traits;
    /** 人生脚本の型と経験エンジンの型の出どころ。"histrio" | "bundled"。 */
    std::string source;
    std::string experienceSource;
    std::string version;
    std::string experienceVersion;
    /** 写しに落ちた理由。 */
    std::string note;
};

/** Histrio に聞き、答えられない分は版を固定した写しを使う。写しも読めなければ std::runtime_error。 */
PersonaLoad load_personas(const integrations::HistrioClient& histrio, const std::string& repo_root);

} // namespace di::opinion_survey
