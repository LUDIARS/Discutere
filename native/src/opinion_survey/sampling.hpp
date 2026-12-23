#pragma once
// 回答者を引いて、答えさせる (spec §3, §4)。
#include <vector>

#include "opinion_survey/rng.hpp"
#include "opinion_survey/types.hpp"

namespace di::opinion_survey {

/** 形の検査。使えない Plan は理由を返す (空なら使える)。 */
std::string plan_problem(const Plan& plan);

/** n 人の回答者を引き、今のまま・各施策・仮の案に答えさせる。plan_problem が空でない Plan は std::invalid_argument。 */
std::vector<Respondent> run_survey(const Plan& plan, const Population& population, const ModelParams& model, int n,
                                   int random_profiles, std::uint64_t seed);

/** 効用 → 5 段階。 */
int to_likert(double utility);

/** 前提 (経験則・セグメント比・副作用・壁・周囲の影響) を ±width 揺らした組を作る。 */
struct Perturbed {
    Plan plan;
    ModelParams model;
};
Perturbed perturb(const Plan& plan, const ModelParams& model, double width, SurveyRng& rng);

} // namespace di::opinion_survey
