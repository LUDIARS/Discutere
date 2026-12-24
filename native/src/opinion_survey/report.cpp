// 結果の JSON を人が読む文書にする (画面の「書き出し」と CLI が使う)。
#include <cmath>
#include <map>

#include "base/strings.hpp"
#include "opinion_survey/respondent_axes.hpp"
#include "opinion_survey/runner.hpp"

namespace di::opinion_survey {
namespace {

std::string pct(double share) { return js_number_to_string(std::round(share * 100)) + "%"; }
std::string points(double share) {
    const double v = std::round(share * 100);
    return (v > 0 ? "+" : "") + js_number_to_string(v == 0 ? 0 : v) + "pt";
}
std::string range(const Json& interval, bool as_points = false) {
    const auto show = [&](const char* key) { return as_points ? points(json_number(interval, key)) : pct(json_number(interval, key)); };
    return show("mid") + " (" + show("lo") + "〜" + show("hi") + ")";
}
/** 向きがはっきりした層だけを並べる。言えない層は出さない。 */
std::string clear_segments(const Json& item) {
    std::string out;
    for (const auto& s : json_array(item, "bySegment"))
        if (json_bool(s, "clear")) out += (out.empty() ? "" : "、") + json_string(s, "label") + " " + points(json_number(json_object(s, "value"), "mid"));
    return out.empty() ? "はっきりした層なし" : out;
}
/** 全体より賛成 (up) か反対に寄る層の名前。値は出さない。寄りの計算が無い前の版の結果は、やり直しを促す。 */
std::string leaning_segments(const Json& policy, bool up) {
    if (!policy.contains("leanBySegment")) return "やり直すと出る";
    std::string out;
    for (const auto& s : json_array(policy, "leanBySegment"))
        if (json_bool(s, "clear") && (json_number(json_object(s, "value"), "mid") > 0) == up)
            out += (out.empty() ? "" : "、") + json_string(s, "label");
    return out.empty() ? "はっきりした層なし" : out;
}
/** 計算の順位。1 ポイントに丸めて並んだ施策は同じ範囲で出す。 */
std::string rank_text(const Json& policy) {
    if (!policy.contains("rank")) return "やり直すと出る";
    const auto from = json_int(policy, "rank"), to = json_int(policy, "rankTo");
    return std::to_string(from) + (to > from ? "〜" + std::to_string(to) : "") + " 位";
}
std::string cell(std::string_view raw) { return str::replace_all(str::collapse_whitespace(raw), "|", "/"); }

std::string chasm_text(const Json& policy) {
    const auto state = json_string(policy, "chasm");
    const auto& d = json_object(policy, "diffusion");
    if (state == "yes") {
        std::string out = "あり。" + pct(json_number(d, "reach")) + "で止まる";
        if (const auto tipping = json_opt_number(d, "tipping")) out += "。" + pct(*tipping) + "まで後押しできれば " + pct(json_number(d, "ceiling")) + "まで広がる";
        return out;
    }
    if (state == "no") return "なし (" + json_string(policy, "shapeLabel") + ")";
    return "判定不能 (やり直しの " + pct(json_number(policy, "chasmShare")) + "で出た)";
}

} // namespace

std::string survey_report(const std::string& topic, const Json& result) {
    std::string out = "# " + topic + "\n\n擬似回答者 " + js_number_to_string(json_number(result, "respondents")) +
                      " 人の意見分析。括弧内は、前提を揺らしてやり直したときの 5〜95% の幅。\n";
    const bool checked = json_number(result, "holdoutVoices") > 0;
    if (!checked) out += "\n**実際の感想との照合はまだしていない。** 以下はすべて仮説として読む。\n";

    const auto& policies = json_array(result, "policies");
    out += "\n## 施策どうしの違い (計算で作った回答から)\n\n対称な合理的ベースラインと行動経済学バイアス（損失回避・サンクコスト・不公平感・現在バイアス・デフォルト効果）から計算した違い。\n\n"
           "| 施策 | 並び | 全体より賛成に寄る層 | 全体より反対に寄る層 | 裏で失うもの | 厳しさで動く幅 |\n|---|---|---|---|---|---|\n";
    for (const auto& p : policies) {
        std::string losses;
        for (const auto& loss : json_array(p, "sideEffects"))
            if (loss.is_string()) losses += (losses.empty() ? "" : "、") + loss.get<std::string>();
        if (losses.empty()) losses = p.contains("sideEffects") ? "なし" : "やり直すと出る";
        const double swing = std::round(std::abs(json_number(p, "optimisticNet") - json_number(p, "strictNet")) * 100);
        out += "| " + cell(json_string(p, "label")) + " | " + rank_text(p) + " | " + cell(leaning_segments(p, true)) + " | " +
               cell(leaning_segments(p, false)) + " | " + cell(losses) + " | " + js_number_to_string(swing) + " ポイント |\n";
    }
    out += "\n";
    if (!json_object(result, "direct").empty()) out += "下の LLM 事前見積もりと順番が食い違うことがある。施策どうしの差とズレの原因はこの表を読む。";
    out += "層は、前提を揺らしても寄る向きが変わらないものだけ。厳しさで動く幅は、裏で失うものと変化への抵抗を 0.5 倍から 1.5 倍にしたときの 賛成 - 反対 の動き。\n";

    // v2.2: 行動経済学バイアスによるズレの分解（新 JSON に behavioralGap があるときだけ表示）
    if (!policies.empty() && policies[0].contains("behavioralGap")) {
        out += "\n## 非合理バイアスによるズレ (合理的評価 vs 行動経済学込み)\n\n"
               "施策そのものの対称評価から、人間の非合理バイアスによってどれだけ賛否がズレるかと主な要因（効用寄与の加重平均）。\n\n"
               "| 施策 | 非合理ズレ (行動 − 合理) | 短期 vs 長期差 | 主なバイアス要因 |\n|---|---|---|---|\n";
        for (const auto& p : policies) {
            const double gap_mid = json_number(json_object(p, "behavioralGap"), "mid");
            const double lt_mid = json_number(json_object(p, "longTermNet"), "mid");
            const double beh_mid = json_number(json_object(p, "support"), "mid") - json_number(json_object(p, "against"), "mid");
            const double lt_diff = lt_mid - beh_mid;
            const auto& bd = json_object(p, "biasBreakdown");
            struct Factor {
                const char* key;
                const char* label;
            };
            constexpr Factor kFactors[] = {
                {"lossAversion", "損失回避"},   {"sunkCost", "サンクコスト"},      {"inequity", "不公平回避"},
                {"presentBias", "現在バイアス"}, {"defaultEffect", "デフォルト効果"}, {"probabilitySalience", "確率加重"},
            };
            std::string drivers;
            for (const auto& f : kFactors) {
                const double v = json_number(bd, f.key);
                if (std::abs(v) < 0.03) continue;
                drivers += (drivers.empty() ? "" : "、") + std::string(f.label) + " (" + (v > 0 ? "+" : "") +
                           js_number_to_string(std::round(v * 100) / 100.0) + ")";
            }
            if (drivers.empty()) drivers = "目立った非合理ズレなし";
            out += "| " + cell(json_string(p, "label")) + " | " + points(gap_mid) + " | " + points(lt_diff) + " | " + cell(drivers) + " |\n";
        }
    }

    out += "\n## 施策への賛否\n\n";
    if (const auto& direct = json_object(result, "direct"); !direct.empty()) {
        out += "LLM に構造化設問カード（仕様・初期値方式・懸念・層構成）を見せて見積もらせた向きと幅。実在の遊び手に聞いたものではない。\n\n"
               "| 施策 | 向き | 幅 (実際にありうる範囲) |\n|---|---|---|\n";
        std::map<std::string, std::string> labels;
        for (const auto& p : policies) labels[json_string(p, "id")] = json_string(p, "label");
        for (const auto& p : json_array(direct, "policies"))
            out += "| " + cell(labels[json_string(p, "id")]) + " | " + json_string(p, "leanLabel") + " | " + json_string(p, "rangeLabel") + " |\n";
        out += "\n割合の数字は 1 件ずつでは外れやすいため出さず、向きと幅の言葉で示す。\n";
    } else if (result.contains("direct")) {
        out += "**賛否の向きは出せていない。** 直接の見積もりが取れなかった (理由は「限界」)。計算の賛成率では代えない。\n";
    } else {
        out += "この調査は向きの見積もりより前のもの。分析をやり直すと出る。提案の文章には、前の版の賛成率が入っていることがある。\n";
    }

    out += "\n## 集団比\n\nこの節は計算で作った回答から出している。施策どうしの違いとして読む。\n\n「周りの何割が使っていれば使うか」で分けた。教科書の比率 (2.5 / 13.5 / 34 / 34 / 16%) は当てはめていない。隔たりは使う人の中の比率と教科書の違い (0% = 同じ)。\n\n| 施策 |";
    std::string rule = "|---|";
    if (!policies.empty())
        for (const auto& g : json_array(policies[0], "groups")) {
            out += " " + json_string(g, "label") + " |";
            rule += "---|";
        }
    out += " 隔たり | キャズム |";
    rule += "---|---|";
    out += "\n" + rule + "\n";
    for (const auto& p : policies) {
        out += "| " + cell(json_string(p, "label")) + " |";
        for (const auto& g : json_array(p, "groups")) out += " " + pct(json_number(json_object(g, "share"), "mid")) + " |";
        const auto gap = json_opt_number(json_object(p, "diffusion"), "textbookGap");
        out += " " + (gap ? pct(*gap) : std::string("使う人なし")) + " | " + chasm_text(p) + " |";
        out += "\n";
    }

    out += "\n## 方向の強さ\n\n| 軸 | 寄せる側 | 強さ | 1 目盛りの効果 | 実際の感想 |\n|---|---|---|---|---|\n";
    for (const auto& d : json_array(result, "directions")) {
        const auto& check = json_object(d, "check");
        // 割合は「寄せる側」を望む人で見せる。
        const bool high = json_string(d, "towardSide") == "high";
        const auto share = [&](double value) { return pct(high ? value : 1 - value); };
        const auto observed = json_opt_number(check, "observedHigh");
        out += "| " + cell(json_string(d, "label")) + " | " + cell(json_string(d, "toward")) + " | " + json_string(d, "verdictLabel") + " | " +
               range(json_object(d, "effect"), true) + " | " + json_string(check, "label") + " (" +
               (observed ? "望む人は感想で " + share(*observed) + "、擬似回答で " + share(json_number(check, "simulatedHigh")) + "、" : "") +
               js_number_to_string(json_number(check, "voicesLow") + json_number(check, "voicesHigh")) + " 件) |\n";
    }

    out += "\n1 目盛りの効果は、寄せる側へ軸の幅の半分だけ動かしたときの賛成率の変化。層ごとに見ると:\n\n";
    for (const auto& d : json_array(result, "directions"))
        out += "- **" + json_string(d, "label") + "を「" + json_string(d, "toward") + "」へ:** " + clear_segments(d) + "\n";

    if (const auto& md = json_object(result, "multidim"); !md.empty()) {
        out += "\n## 多次元構造分析 (PLS・交互作用・派閥クラスタ)\n\n";
        std::map<std::string, std::string> axis_labels;
        for (const auto& d : json_array(result, "directions")) axis_labels[json_string(d, "id")] = json_string(d, "label");
        std::map<std::string, std::string> person_labels;
        for (const auto& a : RESPONDENT_AXES) person_labels[std::string(a.id)] = std::string(a.label);
        const auto human_col = [&](const std::string& raw) -> std::string {
            if (raw.starts_with("axis:")) {
                const auto id = raw.substr(5);
                return axis_labels.contains(id) ? "施策軸「" + axis_labels[id] + "」" : id;
            }
            if (raw.starts_with("person:")) {
                const auto id = raw.substr(7);
                return person_labels.contains(id) ? "特性「" + person_labels[id] + "」" : id;
            }
            return raw;
        };

        const auto& pls = json_object(md, "pls");
        const auto& cols = json_array(pls, "columns");
        const auto& vips = json_array(pls, "vip");
        std::string top_vips;
        for (std::size_t i = 0; i < cols.size() && i < vips.size(); ++i) {
            if (!cols[i].is_string() || !vips[i].is_number()) continue;
            const double v = vips[i].get<double>();
            if (v < 1.0) continue;
            top_vips += (top_vips.empty() ? "" : "、") + human_col(cols[i].get<std::string>()) + " (VIP " +
                        js_number_to_string(std::round(v * 100) / 100.0) + ")";
        }
        if (!top_vips.empty()) out += "- **主要因 (PLS VIP ≥ 1.0):** " + top_vips + "\n";

        std::string top_inter;
        int inter_shown = 0;
        for (const auto& inter : json_array(md, "interactions")) {
            if (!json_bool(inter, "significant") || inter_shown >= 5) continue;
            const double eff = json_number(inter, "effect");
            const auto rid = json_string(inter, "respondentAxis");
            const auto pid = json_string(inter, "policyAxis");
            const auto rlabel = person_labels.contains(rid) ? person_labels[rid] : rid;
            const auto plabel = axis_labels.contains(pid) ? axis_labels[pid] : pid;
            top_inter += (top_inter.empty() ? "" : "、") + rlabel + " × " + plabel + " (" + (eff > 0 ? "+" : "") +
                         js_number_to_string(std::round(eff * 100) / 100.0) + ")";
            ++inter_shown;
        }
        out += "- **強い交互作用 (回答者軸 × 施策軸、多重比較補正済み):** " +
               (top_inter.empty() ? std::string("有意な交互作用なし") : top_inter) + "\n";

        const auto& clusters = json_array(md, "clusters");
        const auto& svd = json_array(md, "svdVariance");
        const double svd_sum = (svd.size() >= 2 && svd[0].is_number() && svd[1].is_number())
                                   ? (svd[0].get<double>() + svd[1].get<double>())
                                   : 0.0;
        const auto split_opt = json_opt_number(md, "factionSplitShare");
        const auto same_k_opt = json_opt_number(md, "clusterKShare");
        bool has_split_axis = false;
        for (const auto& d : json_array(result, "directions"))
            if (json_string(d, "verdict") == "split") has_split_axis = true;

        if (clusters.size() <= 1) {
            out += "- **意見クラスタ:** クラスタ分析では派閥を分けられなかった（主成分上位 2 軸の累積寄与率 " + pct(svd_sum);
            if (split_opt) out += "、やり直しで派閥ありと出た割合 " + pct(*split_opt);
            out += "）\n";
            if (has_split_axis)
                out += "  - なお、事前セグメント別では「層で割れる」軸があるため、上の「方向の強さ」の層別結果も参照すること。\n";
        } else {
            const double sil = json_number(md, "silhouette");
            const bool unstable = (split_opt && *split_opt < 0.5) || (same_k_opt && *same_k_opt < 0.5);
            out += "- **発見された意見クラスタ:** " + std::to_string(clusters.size()) + " 派閥";
            if (unstable) out += "（不安定 — 前提を揺らすと派閥数や割れ方が変わる）";
            out += " (シルエット係数 " + js_number_to_string(std::round(sil * 100) / 100.0) +
                   "、主成分上位 2 軸の累積寄与率 " + pct(svd_sum);
            if (split_opt && same_k_opt)
                out += "、やり直しで派閥あり " + pct(*split_opt) + " / 同じ派閥数 " + pct(*same_k_opt);
            out += ")\n";
            for (const auto& c : clusters) {
                out += "  - クラスタ " + std::to_string(json_int(c, "id") + 1) + ": " + pct(json_number(c, "share")) +
                       " (擬似回答者 " + std::to_string(json_int(c, "count")) + " 人、主構成層: " +
                       json_string(c, "dominantSegmentLabel") + ")\n";
            }
        }
    }

    if (const auto& markets = json_array(result, "byMarket"); !markets.empty()) {
        out += "\n## 市場どうしの違い (計算で作った回答から)\n\n全市場を合わせた 賛成 - 反対 と比べて、どちらへ寄るか。\n\n| 市場 | シェア | 標本数 |";
        std::string mrule = "|---|---|---|";
        for (const auto& p : policies) {
            out += " " + cell(json_string(p, "label")) + " |";
            mrule += "---|";
        }
        out += "\n" + mrule + "\n";
        for (const auto& m : markets) {
            out += "| " + cell(json_string(m, "label")) + " | " + pct(json_number(m, "marketShare")) + " | " +
                   std::to_string(json_int(m, "respondents")) + " |";
            for (const auto& mp : json_array(m, "policies")) {
                const auto& lean = json_object(mp, "lean");
                out += std::string(" ") + (lean.empty()                  ? "やり直すと出る"
                                           : !json_bool(lean, "clear") ? "違いははっきりしない"
                                           : json_number(json_object(lean, "value"), "mid") > 0 ? "全体より賛成に寄る"
                                                                                                : "全体より反対に寄る") + " |";
            }
            out += "\n";
        }
    }

    const auto& writing = json_object(result, "writing");
    if (!json_array(writing, "proposals").empty()) {
        out += "\n## 提案\n";
        for (const auto& p : json_array(writing, "proposals")) out += "\n### " + json_string(p, "title") + "\n\n" + json_string(p, "body") + "\n";
    }
    if (!json_array(writing, "opinions").empty()) {
        out += "\n## 代表の意見 (擬似人格の言葉)\n\n";
        for (const auto& o : json_array(writing, "opinions"))
            out += "- **" + json_string(o, "segment") + "、「" + json_string(o, "policy") + "」に" + (json_number(o, "side") > 0 ? "賛成" : "反対") +
                   ":** " + json_string(o, "text") + "\n";
    }

    out += "\n## この結果を決めているもの\n\n材料を 1 つ抜いて計算し直したときの、賛成 - 反対 の最大の動きと、答えの側が変わった人の割合。\n\n";
    for (const auto& a : json_array(result, "ablations")) {
        double largest = 0;
        for (const auto& v : json_array(a, "netChange"))
            if (std::abs(v.get<double>()) > std::abs(largest)) largest = v.get<double>();
        out += "- **" + json_string(a, "label") + ":** " + points(largest) + "、答えが変わった人 " + pct(json_number(a, "answersChanged")) + "\n";
    }

    out += "\n## 限界\n\n- 答えたのは擬似人格で、実在の遊び手ではない。賛否の向きは LLM の見積もり、違いや動きは「この前提ならこうなる」という読み方をする。\n"
           "- 回帰は、経験則表・感想・人格に入れたものしか返せない。上の「決めているもの」で LLM の経験則の割合が大きいほど、LLM の思い込みに近い。\n";
    if (checked) out += "- 照合に使った感想は、感想を書く人の声で、遊び手全体の比率ではない。\n";
    if (const auto& fit = json_object(result, "fit"); !fit.empty()) {
        const auto conv = json_int(fit, "convergedReplications", 0);
        const auto tot = json_int(fit, "totalReplications", 0);
        if (tot > 0 && conv < tot) {
            out += "- やり直しのうち回帰が収束したのは " + std::to_string(conv) + " / " + std::to_string(tot) +
                   " 回（未収束の回は 0 で埋めず除外）。\n";
        }
    }
    if (const auto& llm_info = json_object(result, "llm"); !llm_info.empty()) {
        if (const auto model = json_string(llm_info, "model"); !model.empty()) {
            out += "- 見積もりと文章生成に使用したモデル: `" + model + "`。\n";
        }
    }
    if (const auto& direct = json_object(result, "direct"); !direct.empty()) {
        if (const auto rho = json_opt_number(direct, "rankCorrelation"); rho && *rho < 0.3) {
            out += "- **警告:** 直接の答えと計算の並びが合わない (Spearman ρ = " + js_number_to_string(std::round(*rho * 100) / 100.0) +
                   ")。経験則表・行動トリガー・副作用の前提と、直接見積もりの設問条件の双方を見直すこと。\n";
        }
    }
    if (const auto& who = json_object(result, "personas"); !who.empty()) {
        const auto from = [&](const char* source, const char* version) {
            return (json_string(who, source) == "histrio" ? "Histrio から読んだ" : "同梱の写し") + (" (" + json_string(who, version) + ")");
        };
        out += "- 擬似人格は " + js_number_to_string(json_number(who, "count")) + " 体。人生脚本の型は" + from("source", "version") + "、経験エンジンの型は" +
               from("experienceSource", "experienceVersion") + "。\n";
    }
    for (const auto& note : json_array(result, "notes"))
        if (note.is_string()) out += "- " + note.get<std::string>() + "\n";
    return out;
}

} // namespace di::opinion_survey
