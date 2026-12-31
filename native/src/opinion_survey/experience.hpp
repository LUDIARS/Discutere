#pragma once
// 経験エンジンの意見形成 (Histrio POST /v1/evaluate) の写し。JSON・通信に依存しない。
// 正本は Histrio (spec/feature/experience-opinion-engine.md §3.2・§3.4、src/opinion.cpp)。Histrio に聞けないときだけ使う。
// 式を直すときは Histrio を先に直し、tests/fixtures/opinion_survey/histrio-evaluate.json を作り直して合わせる。
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 損の重さ。ordinary 以外は、ほかの良い点と足し引きしない。 */
enum class Severity { ordinary, exclusion, uncontrollable, betrayal };
std::string_view severity_id(Severity severity);
std::optional<Severity> severity_from(std::string_view id);

/** 論点 1 つ: どの関心を、良くするか (+1) 悪くするか (-1)、どれだけ強く (0..1)。 */
struct Claim {
    std::string concern;
    int direction = 1;
    double strength = 0;
    Severity severity = Severity::ordinary;
};

struct OpinionReason {
    std::string concern;
    int direction = 1;
    double pull = 0;
    /** ほかの良い点では埋め合わせられない損か。 */
    bool refused = false;
};

/** 人格 1 体の、施策 (ここでは初見のカードや体験の 1 場面) 1 件への賛否。 */
struct PersonaOpinion {
    /** 論点が無いので決まらない。position の 0 を「どちらでもない」と読まない。 */
    bool undetermined = false;
    double position = 0;
    double refusal = 0;
    /** 良い側と悪い側の釣り合い (0..1)。 */
    double conflict = 0;
    /** 関心に触れた大きさ (0..1)。 */
    double stake = 0;
    /** 効いた順に 2 件まで。 */
    std::vector<OpinionReason> reasons;
};

/** 経験エンジンが 1 回に受け取れる上限 (Histrio 側の決まり)。 */
inline constexpr std::size_t EVALUATE_MAX_PERSONAS = 32;
inline constexpr std::size_t EVALUATE_MAX_ITEMS = 32;
inline constexpr std::size_t EVALUATE_MAX_PAIRS = 512;
inline constexpr std::size_t EVALUATE_MAX_CLAIMS = 16;

/** 人格 1 体 × 論点の束。Histrio の結果と同じ値になる。 */
PersonaOpinion form_opinion(const PersonaTrait& persona, const std::vector<Claim>& claims);

/** 同じ (関心・向き・重さ) の論点を 1 つに重ねる。上限を超えたら弱いものから落とす。 */
std::vector<Claim> merge_claims(const std::vector<Claim>& claims);

/** personas (経験エンジンの型の位置) × items の賛否。結果は渡した順。答えられなければ投げる。 */
using EvaluateFn = std::function<std::vector<std::vector<PersonaOpinion>>(const std::vector<std::size_t>& personas,
                                                                    const std::vector<std::vector<Claim>>& items)>;

/** 写しだけで答える EvaluateFn。 */
EvaluateFn local_evaluator(std::vector<PersonaTrait> personas);

} // namespace di::opinion_survey
